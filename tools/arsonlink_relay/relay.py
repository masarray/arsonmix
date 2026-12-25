#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Opaque two-peer TLS tunnel for future ArSonLink Internet transport.

Opt-in operator service, NOT enabled/deployed by the mixer. The relay pairs
random room handles and forwards bytes; clients retain end-to-end pinned TLS,
private invite challenge and owner consent inside that byte stream. Outer TLS
requires a configured certificate; do not expose this service until native
client interoperability, abuse limits, operations and privacy are qualified.
"""
from __future__ import annotations
import argparse
import asyncio
import contextlib
import ipaddress
import re
import ssl
import time
from dataclasses import dataclass, field

JOIN = re.compile(rb"JOIN ([0-9a-f]{32}) ([OH])\n")
CHUNK = 16 * 1024
@dataclass
class Peer:
    role: bytes
    reader: asyncio.StreamReader
    writer: asyncio.StreamWriter

@dataclass
class Room:
    key: bytes
    created: float
    peers: dict[bytes, Peer] = field(default_factory=dict)
    ready: asyncio.Event = field(default_factory=asyncio.Event)
    closed: bool = False
    matched: float = 0.0

class OpaqueRelay:
    def __init__(self, max_rooms: int = 64, per_ip: int = 8,
                 invite_seconds: float = 120., session_seconds: float = 7200.):
        self.max_rooms = max(1, min(max_rooms, 1024))
        self.per_ip = max(1, min(per_ip, 16))
        self.invite_seconds = invite_seconds
        self.session_seconds = session_seconds
        self.rooms: dict[bytes, Room] = {}
        self.spent: dict[bytes, float] = {}
        self.ip_counts: dict[str, int] = {}
        self.connections = 0
        self.forwarded_bytes = 0
    def _prune(self) -> None:
        now = time.monotonic()
        for key, deadline in list(self.spent.items()):
            if deadline <= now:
                self.spent.pop(key, None)
    def _close_room(self, room: Room) -> None:
        if room.closed:
            return
        room.closed = True
        self.rooms.pop(room.key, None)
        # Reject a reused room identifier during the original invitation
        # lifetime. Never retain arbitrary unbounded room identifiers.
        self.spent[room.key] = time.monotonic() + self.invite_seconds
        room.ready.set()
        for peer in room.peers.values():
            peer.writer.close()
    async def _deny(self, writer: asyncio.StreamWriter) -> None:
        with contextlib.suppress(Exception):
            writer.write(b"NO\n")
            await asyncio.wait_for(writer.drain(), 1)
    async def _wait_match(self, room: Room, peer: Peer) -> bool:
        # Never pre-read bytes: MATCH may race the first inner TLS record.
        deadline = room.created + self.invite_seconds
        while not room.ready.is_set():
            if peer.reader.at_eof() or peer.writer.is_closing() or time.monotonic() >= deadline:
                return False
            with contextlib.suppress(asyncio.TimeoutError):
                await asyncio.wait_for(room.ready.wait(), .2)
        return not room.closed and room.matched > 0
    async def _pump(self, room: Room, peer: Peer, other: Peer) -> None:
        while not room.closed:
            remaining = self.session_seconds - (time.monotonic() - room.matched)
            if remaining <= 0:
                return
            # No payload parsing, logging, reassembly or decryption beyond
            # the OUTER TLS connection. The inner stream is opaque ciphertext.
            data = await asyncio.wait_for(peer.reader.read(CHUNK), min(60., remaining))
            if not data or room.closed:
                return
            other.writer.write(data)
            self.forwarded_bytes += len(data)
            await asyncio.wait_for(other.writer.drain(), min(5., remaining))
    async def handle(self, reader: asyncio.StreamReader, writer: asyncio.StreamWriter) -> None:
        address = writer.get_extra_info("peername")
        ip = str(address[0]) if address else "unknown"
        room: Room | None = None
        admitted = False
        try:
            if self.connections >= self.max_rooms * 2 or self.ip_counts.get(ip, 0) >= self.per_ip:
                await self._deny(writer)
                return
            admitted = True
            self.connections += 1
            self.ip_counts[ip] = self.ip_counts.get(ip, 0) + 1
            writer.transport.set_write_buffer_limits(high=4 * CHUNK, low=CHUNK)
            line = await asyncio.wait_for(reader.readline(), 4.)
            match = JOIN.fullmatch(line) if len(line) <= 64 else None
            if match is None:
                await self._deny(writer)
                return
            key, role = match.groups()
            self._prune()
            if key in self.spent or len(self.spent) >= self.max_rooms * 32:
                await self._deny(writer)
                return
            room = self.rooms.get(key)
            if room is None:
                if len(self.rooms) >= self.max_rooms:
                    await self._deny(writer)
                    return
                room = Room(key, time.monotonic())
                self.rooms[key] = room
            if room.closed or room.matched or role in room.peers or time.monotonic()-room.created >= self.invite_seconds:
                # A duplicate role must not terminate a legitimate waiting peer.
                room = None
                await self._deny(writer)
                return
            peer = Peer(role, reader, writer)
            room.peers[role] = peer
            if len(room.peers) == 2:
                room.matched = time.monotonic()
                # Write MATCH to BOTH outer writers before starting any
                # forwarding. Neither endpoint can receive ciphertext first.
                for p in room.peers.values():
                    p.writer.write(b"MATCH\n")
                room.ready.set()
            elif not await self._wait_match(room, peer):
                return
            if room.closed or not room.matched:
                return
            await asyncio.wait_for(writer.drain(), 2.)
            other = room.peers[b"H" if role == b"O" else b"O"]
            await self._pump(room, peer, other)
        except (asyncio.TimeoutError, ConnectionError, ssl.SSLError, ValueError, OSError):
            pass
        finally:
            if room is not None:
                self._close_room(room)
            if admitted:
                self.connections -= 1
                count = self.ip_counts[ip] - 1
                if count:
                    self.ip_counts[ip] = count
                else:
                    self.ip_counts.pop(ip, None)
            writer.close()
            with contextlib.suppress(Exception):
                await asyncio.wait_for(writer.wait_closed(), 1.)
    def tls_context(self, cert: str, key: str) -> ssl.SSLContext:
        ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        ctx.minimum_version = ssl.TLSVersion.TLSv1_3
        ctx.load_cert_chain(cert, key)
        return ctx
    async def serve(self, host: str, port: int, ctx: ssl.SSLContext) -> asyncio.AbstractServer:
        return await asyncio.start_server(self.handle, host, port, ssl=ctx,
                                          ssl_handshake_timeout=5., limit=4*CHUNK)

async def run(args: argparse.Namespace) -> None:
    address = ipaddress.ip_address(args.bind)
    if not address.is_loopback and not args.explicit_public_bind:
        raise SystemExit("Public bind requires explicit operator authorization.")
    relay = OpaqueRelay(max_rooms=args.max_rooms, per_ip=args.per_ip)
    server = await relay.serve(args.bind, args.port, relay.tls_context(args.cert, args.key))
    async with server:
        await server.serve_forever()

def main() -> None:
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--bind",default="127.0.0.1")
    p.add_argument("--port",type=int,default=443)
    p.add_argument("--cert",required=True)
    p.add_argument("--key",required=True)
    p.add_argument("--max-rooms",type=int,default=64)
    p.add_argument("--per-ip",type=int,default=8)
    p.add_argument("--explicit-public-bind",action="store_true")
    asyncio.run(run(p.parse_args()))

if __name__ == "__main__":
    main()
