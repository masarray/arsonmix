# SPDX-License-Identifier: AGPL-3.0-only
"""Ephemeral Windows CEF smoke server. Never used by the BrowserRuntime."""
import argparse
import ssl
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import urlsplit

PAGE = b"""<!DOCTYPE html><html><head><meta charset="utf-8"><title>CEF test</title>
<style>html,body{margin:0;width:100%;height:100%;background:#223344}</style></head><body>
<script>
let tick = 0;
function request(host) {
  return new Promise(resolve => {
    const script = document.createElement('script');
    const finish = ok => { script.remove(); resolve(ok); };
    script.onload = () => finish(true);
    script.onerror = () => finish(false);
    script.src = 'https://' + host + '/probe.js?n=' + tick;
    document.head.append(script);
  });
}
async function probe() {
  ++tick;
  const [allowed, tested] = await Promise.all([request('control.example.test'),request('analytics.163.com')]);
  const color = allowed ? (tested ? '#278a75' : '#bb6418') : '#b00000';
  document.documentElement.style.background = document.body.style.background = color;
  if (tick < 180) setTimeout(probe, 300);
}
window.addEventListener('click', () => {
  const context = new AudioContext();
  const oscillator = context.createOscillator();
  const gain = context.createGain();
  oscillator.frequency.value = 440;
  gain.gain.value = 0.25;
  oscillator.connect(gain).connect(context.destination);
  oscillator.start();
  context.resume();
}, {once:true});
probe();
</script>
</body></html>"""


class Fixture(BaseHTTPRequestHandler):
    def do_GET(self):
        host = self.headers.get("Host", "")
        path = urlsplit(self.path).path
        if host == "fixture.armix.test" and path == "/":
            payload, content_type = PAGE, "text/html; charset=utf-8"
        elif host in ("analytics.163.com", "control.example.test") and path == "/probe.js":
            payload, content_type = b"/* fixture script */", "application/javascript"
        else:
            self.send_error(404)
            return
        self.send_response(200)
        self.send_header("Content-Type", content_type)
        self.send_header("Content-Length", str(len(payload)))
        self.send_header("Cache-Control", "no-store")
        self.send_header("X-Content-Type-Options", "nosniff")
        self.end_headers()
        try:
            self.wfile.write(payload)
        except (ConnectionResetError, BrokenPipeError):
            pass


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("certificate")
    parser.add_argument("key")
    args = parser.parse_args()
    context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    context.load_cert_chain(args.certificate, args.key)
    with ThreadingHTTPServer(("127.0.0.1", 443), Fixture) as server:
        server.socket = context.wrap_socket(server.socket, server_side=True)
        server.serve_forever()


if __name__ == "__main__":
    main()
