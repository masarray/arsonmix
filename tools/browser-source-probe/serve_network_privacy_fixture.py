# SPDX-License-Identifier: AGPL-3.0-only
"""Ephemeral Windows CEF smoke server. Never used by the BrowserRuntime."""
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import urlsplit

PAGE = b"""<!DOCTYPE html><html><head><meta charset="utf-8"><title>CEF test</title>
<style>html,body{margin:0;width:100%;height:100%;background:#223344}</style></head><body>
<script>
let tick = 0, audioContext;
function request(host) {
  return new Promise(resolve => {
    const script = document.createElement('script');
    const finish = ok => { script.remove(); resolve(ok); };
    script.onload = () => finish(true);
    script.onerror = () => finish(false);
    script.src = 'http://' + host + ':18080/probe.js?n=' + tick;
    document.head.append(script);
  });
}
async function probe() {
  ++tick;
  const [allowed, tested] = await Promise.all([request('control.example.test'),request('ads.armix-fixture.test')]);
  const color = allowed ? (tested ? '#278a75' : '#bb6418') : '#b00000';
  document.documentElement.style.background = document.body.style.background = color;
  if (tick < 180) setTimeout(probe, 300);
}
window.addEventListener('click', () => {
  const context = audioContext = new AudioContext();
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


HTTPS_PAGE = b"""<!DOCTYPE html><html><head><meta charset="utf-8"><title>CEF HTTPS egress test</title>
<style>html,body{margin:0;width:100%;height:100%;background:#223344}</style></head><body>
<script>
let tick = 0, audioContext, busy = false;
async function request(url) {
  try {
    await fetch(url, {mode:'no-cors', credentials:'omit', cache:'no-store',
      referrerPolicy:'no-referrer', redirect:'error', signal:AbortSignal.timeout(7000)});
    return true;
  } catch (_) { return false; }
}
async function probe() {
  if (busy || tick >= 3) return;
  busy = true;
  ++tick;
  document.documentElement.style.background = document.body.style.background = '#223344';
  const [allowed, tested] = await Promise.all([
    request('https://www.google.com/generate_204'),
    request('https://pagead2.googlesyndication.com/pagead/js/adsbygoogle.js')
  ]);
  document.documentElement.style.background = document.body.style.background =
    allowed ? (tested ? '#278a75' : '#bb6418') : '#b00000';
  busy = false;
}
window.addEventListener('click', () => {
  if (audioContext) { probe(); return; }
  const context = audioContext = new AudioContext();
  const oscillator = context.createOscillator();
  const gain = context.createGain();
  oscillator.frequency.value = 440;
  gain.gain.value = 0.25;
  oscillator.connect(gain).connect(context.destination);
  oscillator.start();
  context.resume();
});
probe();
</script></body></html>"""


class Fixture(BaseHTTPRequestHandler):
    def do_GET(self):
        host = self.headers.get("Host", "").removesuffix(":18080")
        path = urlsplit(self.path).path
        if host == "fixture.armix.test" and path == "/https":
            payload, content_type = HTTPS_PAGE, "text/html; charset=utf-8"
        elif host == "fixture.armix.test" and path == "/":
            payload, content_type = PAGE, "text/html; charset=utf-8"
        elif host in ("ads.armix-fixture.test", "control.example.test") and path == "/probe.js":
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
    with ThreadingHTTPServer(("127.0.0.1", 18080), Fixture) as server:
        print("LOOPBACK_HTTP_READY", flush=True)
        server.serve_forever()


if __name__ == "__main__":
    main()
