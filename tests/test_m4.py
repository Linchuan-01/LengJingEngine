"""M4 tests: real //net fetch/XHR and page.load resource fetching."""

import http.server
import os
import socketserver
import sys
import threading
import time

OUT_DIR = (
    os.environ.get("LENGJING_ENGINE_OUT")
    or (sys.argv[1] if len(sys.argv) > 1 else r"E:\SoftWare\chromium-156.0.8078.47.1\src\out\Mirage")
)
sys.path.insert(0, OUT_DIR)

import LengJingEngine  # noqa: E402


class Handler(http.server.BaseHTTPRequestHandler):
    def do_GET(self):
        if self.path == "/data":
            body = b"hello from LengJingEngine"
            self.send_response(200)
            self.send_header("Content-Type", "text/plain")
            self.send_header("X-Test", "net")
            self.send_header("Set-Cookie", "srv=1; Path=/")
            self.send_header("Content-Length", str(len(body)))
            self.end_headers()
            self.wfile.write(body)
            return
        if self.path == "/cookie":
            body = self.headers.get("Cookie", "").encode()
            self.send_response(200)
            self.send_header("Content-Type", "text/plain")
            self.send_header("Content-Length", str(len(body)))
            self.end_headers()
            self.wfile.write(body)
            return
        if self.path == "/slow":
            time.sleep(0.2)
            body = b"slow response"
            self.send_response(200)
            self.send_header("Content-Type", "text/plain")
            self.send_header("Content-Length", str(len(body)))
            self.end_headers()
            self.wfile.write(body)
            return
        if self.path == "/page":
            body = (b"<html><body><script>window.NAV = 7;</script>"
                    b"<div id='nav'>ok</div></body></html>")
            self.send_response(200)
            self.send_header("Content-Type", "text/html")
            self.send_header("Set-Cookie", "nav=1; Path=/")
            self.send_header("Content-Length", str(len(body)))
            self.end_headers()
            self.wfile.write(body)
            return
        if self.path == "/app.js":
            body = b"window.EXT = 42;"
            self.send_response(200)
            self.send_header("Content-Type", "application/javascript")
            self.send_header("Content-Length", str(len(body)))
            self.end_headers()
            self.wfile.write(body)
            return
        if self.path == "/dyn-a.js":
            body = (
                b"window.DYN_A = 1;"
                b"var s = document.createElement('script');"
                b"s.src = '/dyn-b.js';"
                b"s.onload = function(){ window.DYN_B_LOADED = 1; };"
                b"document.head.appendChild(s);"
            )
            self.send_response(200)
            self.send_header("Content-Type", "application/javascript")
            self.send_header("Content-Length", str(len(body)))
            self.end_headers()
            self.wfile.write(body)
            return
        if self.path == "/dyn-b.js":
            body = b"window.DYN_B = 2;"
            self.send_response(200)
            self.send_header("Content-Type", "application/javascript")
            self.send_header("Content-Length", str(len(body)))
            self.end_headers()
            self.wfile.write(body)
            return
        self.send_error(404)

    def log_message(self, *args):
        pass


def drain(ctx, rounds=50):
    for _ in range(rounds):
        ctx.advance(10)
        time.sleep(0.005)


def main():
    with socketserver.TCPServer(("127.0.0.1", 0), Handler) as server:
        port = server.server_address[1]
        thread = threading.Thread(target=server.serve_forever, daemon=True)
        thread.start()
        base = f"http://127.0.0.1:{port}/"
        try:
            with LengJingEngine.Runtime(config={"real_network": True}) as rt:
                ctx = rt.new_context(url=base)
                ctx.eval(f"""
                  window.R = {{}};
                  fetch('{base}data').then(r => {{
                    R.status = r.status;
                    R.body = r.text();
                    R.header = r.headers.get('x-test');
                    return R.body;
                  }}).then(t => {{ R.text = t; R.cookie = document.cookie; }})
                    .catch(e => R.err = String(e));
                """)
                drain(ctx, 20)
                r = ctx.eval("R")
                print("fetch:", r)
                assert r["status"] == 200
                assert r["text"] == "hello from LengJingEngine"
                assert r["header"] == "net"
                assert "srv=1" in r["cookie"]

                ctx.eval(f"""
                  document.cookie = 'a=1; path=/';
                  fetch('{base}cookie').then(r => r.text())
                    .then(t => R.cookie_echo = t)
                    .catch(e => R.cookie_err = String(e));
                """)
                drain(ctx, 20)
                cookie_echo = ctx.eval("R")
                print("cookie:", cookie_echo)
                assert "a=1" in cookie_echo["cookie_echo"]

                ctx.eval(f"""
                  window.AB = {{}};
                  const controller = new AbortController();
                  fetch('{base}slow', {{signal: controller.signal}})
                    .then(r => r.text()).then(t => AB.text = t)
                    .catch(e => AB.err = String(e));
                  setTimeout(() => controller.abort(), 10);
                """)
                drain(ctx, 80)
                aborted = ctx.eval("AB")
                print("abort:", aborted)
                assert "ABORTED" in aborted.get("err", "")

                ctx.eval(f"""
                  window.X = {{}};
                  var x = new XMLHttpRequest();
                  x.open('GET', '{base}data', true);
                  x.onload = () => {{
                    X.status = x.status;
                    X.text = x.responseText;
                    X.header = x.getResponseHeader('X-Test');
                  }};
                  x.onerror = () => X.err = 'error';
                  x.send();
                """)
                drain(ctx, 20)
                x = ctx.eval("X")
                print("xhr:", x)
                assert x["status"] == 200
                assert x["text"] == "hello from LengJingEngine"
                assert x["header"] == "net"

                ctx.eval(f"""
                  __lengjing__.page.load({{
                    baseURL: '{base}',
                    html: '<html><body><script src="/app.js"></script></body></html>',
                    resources: {{}},
                  }});
                """)
                assert ctx.eval("window.EXT") == 42
                print("page.load external:", ctx.eval("window.EXT"))

                nav = ctx.navigate(base + "page")
                print("navigate:", nav)
                assert nav["status"] == 200
                assert ctx.eval("window.NAV") == 7
                assert "nav=1" in ctx.eval("document.cookie")

                ctx.eval("""
                  window.DYN_A = 0;
                  window.DYN_B = 0;
                  window.DYN_B_LOADED = 0;
                  window.DYN_LOADED = 0;
                  window.DYN_INLINE = 0;
                  window.DYN_CURRENT = '';
                  window.DYN_ERR = 0;
                  var ds = document.createElement('script');
                  ds.src = '/dyn-a.js';
                  ds.onload = function(){ window.DYN_LOADED = 1; };
                  ds.onerror = function(){ window.DYN_ERR = 99; };
                  document.head.appendChild(ds);
                  var inl = document.createElement('script');
                  inl.textContent = 'window.DYN_INLINE = 7; window.DYN_CURRENT = document.currentScript.tagName;';
                  document.head.appendChild(inl);
                  var bad = document.createElement('script');
                  bad.src = '/missing.js';
                  bad.onerror = function(){ window.DYN_ERR = 1; };
                  document.head.appendChild(bad);
                """)
                drain(ctx, 20)
                dyn = ctx.eval("""
                  ({a: window.DYN_A, b: window.DYN_B, bl: window.DYN_B_LOADED,
                    loaded: window.DYN_LOADED, inline: window.DYN_INLINE,
                    current: window.DYN_CURRENT, err: window.DYN_ERR})
                """)
                print("dynamic script:", dyn)
                assert dyn["a"] == 1
                assert dyn["b"] == 2
                assert dyn["bl"] == 1
                assert dyn["loaded"] == 1
                assert dyn["inline"] == 7
                assert dyn["current"] == "SCRIPT"
                assert dyn["err"] == 1
                ctx.close()

                with LengJingEngine.Runtime(config={"real_network": True}) as teardown_rt:
                    teardown_ctx = teardown_rt.new_context(url=base)
                    teardown_ctx.eval(
                        "window.INFLIGHT = 0;"
                        "fetch('" + base + "slow').then(function(){window.INFLIGHT=1;})"
                        ".catch(function(){});"
                        "var pending_xhr = new XMLHttpRequest();"
                        "pending_xhr.open('GET', '" + base + "slow', true);"
                        "pending_xhr.send();"
                    )
                    teardown_ctx.advance(0)
                    teardown_ctx.close()
                print("pending network teardown: OK")
        finally:
            server.shutdown()
            server.server_close()
    print("\nM4 OK")


if __name__ == "__main__":
    main()

