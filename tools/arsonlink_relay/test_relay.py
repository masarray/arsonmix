#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
import asyncio
import hashlib
import ssl
import subprocess
import tempfile
from pathlib import Path
from relay import OpaqueRelay

def certificate(folder, name):
    cert, key = folder / (name+".pem"), folder / (name+".key")
    subprocess.run(["openssl","req","-new","-newkey","rsa:2048","-x509","-nodes",
                    "-days","1","-subj","/CN=localhost","-keyout",str(key),"-out",str(cert)],
                   check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    return str(cert),str(key)

class Inner:
    def __init__(self, ctx, outer, server):
        self.reader,self.writer=outer
        self.rx,self.tx=ssl.MemoryBIO(),ssl.MemoryBIO()
        self.tls=ctx.wrap_bio(self.rx,self.tx,server_side=server)
    async def flush(self):
        while self.tx.pending:
            self.writer.write(self.tx.read())
        await self.writer.drain()
    async def perform(self, method, *args):
        while True:
            try:
                value=method(*args)
                await self.flush()
                return value
            except ssl.SSLWantReadError:
                await self.flush()
                data=await self.reader.read(16384)
                assert data
                self.rx.write(data)
            except ssl.SSLWantWriteError:
                await self.flush()

async def verify(folder):
    relay_cert,relay_key=certificate(folder,"relay")
    inner_cert,inner_key=certificate(folder,"host")
    relay=OpaqueRelay(invite_seconds=2,session_seconds=20)
    server=await relay.serve("127.0.0.1",0,relay.tls_context(relay_cert,relay_key))
    port=server.sockets[0].getsockname()[1]
    outer=ssl.create_default_context(cafile=relay_cert)
    outer.minimum_version=ssl.TLSVersion.TLSv1_3
    inner_server=relay.tls_context(inner_cert,inner_key)
    # Application checks exact expected fingerprint before private token.
    inner_client=ssl.SSLContext(ssl.PROTOCOL_TLS_CLIENT)
    inner_client.check_hostname=False
    inner_client.verify_mode=ssl.CERT_NONE
    inner_client.minimum_version=ssl.TLSVersion.TLSv1_3
    room="1234567890abcdef1234567890abcdef"
    async def connect(role, handle=room):
        r,w=await asyncio.open_connection("127.0.0.1",port,ssl=outer,server_hostname="localhost")
        w.write(("JOIN "+handle+" "+role+"\n").encode()); await w.drain()
        return r,w
    async def close(w):
        w.close()
        try: await asyncio.wait_for(w.wait_closed(),1)
        except (TimeoutError,ConnectionError): pass
    async with server:
        owner=await connect("O")
        duplicate=await connect("O")
        assert await duplicate[0].readline()==b"NO\n"
        await close(duplicate[1])
        helper=await connect("H")
        assert await owner[0].readline()==await helper[0].readline()==b"MATCH\n"
        h=Inner(inner_server,owner,True)
        c=Inner(inner_client,helper,False)
        await asyncio.gather(h.perform(h.tls.do_handshake),c.perform(c.tls.do_handshake))
        expected=hashlib.sha256(ssl.PEM_cert_to_DER_cert(Path(inner_cert).read_text())).digest()
        assert hashlib.sha256(c.tls.getpeercert(binary_form=True)).digest()==expected
        # A different fingerprint must not authenticate the endpoint.
        assert hashlib.sha256(c.tls.getpeercert(binary_form=True)).digest()!=bytes(32)
        payload=b"private-invite-not-visible-to-relay"
        await c.perform(c.tls.write,payload)
        assert await h.perform(h.tls.read,len(payload))==payload
        await h.perform(h.tls.write,b"accepted")
        assert await c.perform(c.tls.read,8)==b"accepted"
        assert relay.forwarded_bytes>len(payload)+8
        await close(owner[1]); await close(helper[1])
        # Let the terminal room be retired before retrying its invitation.
        for _ in range(20):
            if not relay.rooms: break
            await asyncio.sleep(.02)
        reused=await connect("O")
        assert await reused[0].readline()==b"NO\n"
        await close(reused[1])
    print("ARSONLINK_OPAQUE_RELAY_NESTED_TLS_PIN_ROUNDTRIP_PASS")

if __name__=="__main__":
    with tempfile.TemporaryDirectory() as td:
        asyncio.run(asyncio.wait_for(verify(Path(td)),20))
