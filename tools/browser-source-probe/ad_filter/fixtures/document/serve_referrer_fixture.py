#!/usr/bin/env python3
"""Loopback-only HTTP fixture; observe the actual Referer received on the wire."""
from http.server import SimpleHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from urllib.parse import urlsplit
import json

class Handler(SimpleHTTPRequestHandler):
    def __init__(self, *args, **kwargs):
        super().__init__(*args, directory=str(Path(__file__).resolve().parent), **kwargs)

    def do_GET(self):
        parts = urlsplit(self.path)
        if parts.path != "/referrer-probe.js":
            return super().do_GET()
        kind = parts.query
        if kind not in {"cross", "same", "none"}:
            self.send_error(400)
            return
        ref = self.headers.get("Referer", "")
        observed = "wrong"
        if not ref:
            observed = "none"
        else:
            for host in ("on.armix.test", "off.armix.test", "inherited.armix.test"):
                prefix = f"http://{host}:18764/"
                if ref == prefix:
                    observed = "origin"
                elif ref in (prefix + "referrer-policy-smoke.html?cap", prefix + "referrer-policy-smoke.html?full"):
                    observed = "full"
        payload = ("window.referrerProbe(" + json.dumps(kind) + "," + json.dumps(observed) + ");").encode()
        self.send_response(200)
        self.send_header("Content-Type", "application/javascript")
        self.send_header("Cache-Control", "no-store")
        self.send_header("Content-Length", str(len(payload)))
        self.end_headers()
        self.wfile.write(payload)

if __name__ == "__main__":
    ThreadingHTTPServer(("127.0.0.1", 18764), Handler).serve_forever()
