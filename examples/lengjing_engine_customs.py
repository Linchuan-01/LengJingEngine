"""海关瑞数完整链路示例：挑战求解、页面加载、签名请求与响应解密。"""

from __future__ import annotations

import json
import re

import requests

import LengJingEngine
from LengJingEngineRuishu import RuishuSolver


class CustomsExample:
    """在 LengJingEngine 中完成瑞数挑战到 queryList 查询的完整流程。"""

    PAGE = (
        "https://credit.customs.gov.cn/ccppwebserver/pages/ccpp/html/"
        "directory.html"
    )
    API = "https://credit.customs.gov.cn/ccppserver/ccpp/queryList"
    UA = LengJingEngine.Fingerprint.chrome156_win64().to_dict()["navigator"]["userAgent"]
    QUERY_BODY = (
        '{"manaType":"0","apanage":"","depCodeChg":"",'
        '"curPage":"1","pageSize":20}'
    )
    WORKER_JS = r"""
    (function(){
      var blobText = {};
      var OB = window.Blob;
      window.Blob = __lengjing__.wrapNative(function(parts, opts) {
        var b = new OB(parts, opts); var txt = '';
        try { for (var i=0;i<parts.length;i++)
          txt += (typeof parts[i]==='string')?parts[i]:String(parts[i]); } catch(e){}
        b.__text = txt; return b;
      }, 'Blob');
      var ocu = URL.createObjectURL;
      URL.createObjectURL = __lengjing__.wrapNative(function(b) {
        var u = ocu.apply(URL, arguments);
        if (b && typeof b.__text === 'string') blobText[u] = b.__text;
        return u;
      }, 'createObjectURL');
      function WorkerImpl(url) {
        var worker = this; worker.onmessage = null; worker.onerror = null;
        worker.__listeners = [];
        var text = blobText[url] || '';
        var scope = {
          navigator: navigator, location: location, crypto: crypto,
          performance: performance, console: console,
          close: function(){}, importScripts: function(){},
          addEventListener: function(t, fn){ if (t==='message') worker.__listeners.push(fn); },
          removeEventListener: function(){},
          postMessage: function(msg){
            var ev = {data: msg};
            setTimeout(function(){
              try {
                if (typeof worker.onmessage==='function') worker.onmessage(ev);
                for (var i=0;i<worker.__listeners.length;i++) worker.__listeners[i](ev);
              } catch(e){}
            }, 0);
          }
        };
        scope.self = scope; scope.globalThis = scope;
        try {
          var fn = new Function('self','navigator','location','crypto','performance',
            'console','OffscreenCanvas','Blob','URL','postMessage','onmessage', text);
          fn.call(scope, scope, navigator, location, crypto, performance, console,
                  undefined, window.Blob, window.URL, scope.postMessage, null);
        } catch(e){}
        worker.postMessage = function(msg){
          if (typeof scope.onmessage==='function') scope.onmessage({data:msg});
        };
        worker.terminate = function(){};
        return worker;
      }
      window.Worker = __lengjing__.wrapNative(WorkerImpl, 'Worker');
    })();
    """
    STUB_RUN_JS = r"""
    (function(){
      var real = {
        window: window, self: self, top: top, parent: parent,
        document: document, navigator: navigator, screen: screen,
        location: location, history: history, localStorage: localStorage,
        sessionStorage: sessionStorage, performance: performance, crypto: crypto,
        XMLHttpRequest: XMLHttpRequest, Blob: Blob, URL: URL, Worker: Worker
      };
      var realTs = globalThis.$_ts;
      var payload = __lengjing__.data.s.payload2;
      var stubSource = __lengjing__.data.s.stubSource;
      try {
        (0, eval)(stubSource);
        var h = __envSetup(payload);
        var fw = h.window, fd = h.document;
        try { fw.XMLHttpRequest = real.XMLHttpRequest; } catch (e) {}
        try { fw.OffscreenCanvas = undefined; } catch (e) {}
        try { fw.Worker = real.Worker; } catch (e) {}
        var ck = __lengjing__.data.s.seedCookie;
        for (var i = 0; i < ck.length; i++) { try { fd.cookie = ck[i]; } catch (e) {} }
        var setG = function(n, v) { try { Object.defineProperty(globalThis, n,
          { value: v, configurable: true, writable: true }); } catch (e) {} };
        setG('window', fw); setG('self', fw); setG('top', fw); setG('parent', fw);
        setG('document', fd); setG('navigator', fw.navigator);
        setG('screen', fw.screen); setG('location', fw.location);
        setG('history', fw.history);
        setG('OffscreenCanvas', undefined);
        setG('XMLHttpRequest', real.XMLHttpRequest);
        globalThis.$_ts = realTs;
        (0, eval)(__lengjing__.data.s.extSource);
      } finally {
        var rset = function(n, v) { try { Object.defineProperty(globalThis, n,
          { value: v, configurable: true, writable: true }); } catch (e) {} };
        rset('window', real.window); rset('self', real.self);
        rset('top', real.top); rset('parent', real.parent);
        rset('document', real.document); rset('navigator', real.navigator);
        rset('screen', real.screen); rset('location', real.location);
        rset('history', real.history); rset('localStorage', real.localStorage);
        rset('sessionStorage', real.sessionStorage);
        rset('Blob', real.Blob); rset('URL', real.URL); rset('Worker', real.Worker);
        rset('XMLHttpRequest', real.XMLHttpRequest);
        globalThis.$_ts = realTs;
      }
    })();
    """

    def __init__(self) -> None:
        self.solver = RuishuSolver()

    @staticmethod
    def download_scripts(
        session: requests.Session,
        html: str,
        url: str,
    ) -> dict[str, str]:
        resources = {}
        for match in re.finditer(r'<script[^>]*src="([^"]+)"', html):
            absolute = requests.compat.urljoin(url, match.group(1))
            resources[absolute] = session.get(absolute, timeout=20).text
        return resources

    def run(self) -> None:
        session = requests.Session()
        session.headers["User-Agent"] = self.UA
        session.headers["Accept-Language"] = "zh-CN,zh;q=0.9"

        first = session.get(self.PAGE, timeout=20)
        print("challenge:", first.status_code, len(first.text))
        state = self.solver.solve_state(first.text, first.url, self.UA, session)
        if not state:
            print("challenge solve failed")
            return
        print(
            "solved:",
            {key: len(value) for key, value in state["cookies"].items()},
            "storage:",
            sorted(state["local"]),
            sorted(state["session"]),
        )

        session.cookies.update(state["cookies"])
        for cookie in first.cookies:
            session.cookies.set(cookie.name, cookie.value)
        second = session.get(self.PAGE, timeout=20)
        print("replay:", second.status_code, len(second.text))
        if second.status_code != 200:
            return

        challenge2 = self.solver.parse_challenge(second.text)
        if not challenge2:
            print("second page has no challenge script")
            return
        ext_url2 = requests.compat.urljoin(second.url, challenge2["ext_src"])
        resources = self.download_scripts(session, second.text, second.url)
        ext_source = resources.get(ext_url2, "")
        print("scripts:", len(resources), "signer:", len(ext_source))

        html = re.sub(
            r"<script[^>]*r='m'[^>]*>\s*</script>",
            "",
            second.text,
            flags=re.I,
        )
        payload2 = {
            "url": second.url,
            "ua": self.UA,
            "meta_id": challenge2["meta_id"],
            "meta_content": challenge2["meta_content"],
            "ts_code": challenge2["ts_code"],
            "ext_src": ext_url2,
            "env_mode": "form",
        }
        stub_source = self.solver.state_stub()
        seed_o = first.cookies.get("CKvDhNH2GZibO") or ""
        seed_p = state["cookies"].get("CKvDhNH2GZibP", "")
        with LengJingEngine.Runtime() as runtime:
            ctx = runtime.new_context(url=second.url)
            self.inject_state(ctx, state)
            ctx.expose(lambda text: print("LOG", text, flush=True), "log")
            ctx.expose(
                {
                    "baseURL": second.url,
                    "html": html,
                    "resources": resources,
                    "headers": [
                        ["Content-Type", "text/html"],
                        [
                            "Set-Cookie",
                            "CKvDhNH2GZibO=%s; Path=/; Secure; HttpOnly" % seed_o,
                        ],
                    ],
                    "payload2": payload2,
                    "stubSource": stub_source,
                    "seedCookie": [
                        "enable_CKvDhNH2GZib=true; path=/",
                        "CKvDhNH2GZibP=%s; path=/" % seed_p,
                    ],
                    "extSource": ext_source,
                },
                "s",
            )
            ctx.eval("__lengjing__.page.load(__lengjing__.data.s)")
            for _ in range(30):
                ctx.advance(20)
            ctx.eval(self.WORKER_JS)
            ctx.eval(self.STUB_RUN_JS)
            for _ in range(30):
                ctx.advance(20)
            self._sign_query(ctx)
            entry = ctx.eval("__lengjing__.netLog.entries")[-1]
            signed_url = entry.get("url")
            signed_header = (entry.get("headers") or {}).get("cw2qEsfh", "")
            print("signed:", signed_url)
            if "cw2qEsfh=" not in (signed_url or "") or not signed_header:
                print("signing failed")
                return
            response = self._submit_query(signed_url, signed_header, seed_o, seed_p)
            self._decrypt_response(ctx, response.text)

    def inject_state(self, ctx, state: dict) -> None:
        for name, value in state["cookies"].items():
            if name == "CKvDhNH2GZibO":
                continue
            ctx.eval(
                "document.cookie = "
                + json.dumps("%s=%s; path=/" % (name, value))
            )
        for key, value in state["local"].items():
            ctx.eval(
                "localStorage.setItem(%s, %s)"
                % (json.dumps(key), json.dumps(value))
            )
        for key, value in state["session"].items():
            ctx.eval(
                "sessionStorage.setItem(%s, %s)"
                % (json.dumps(key), json.dumps(value))
            )

    def _sign_query(self, ctx) -> None:
        ctx.eval(
            """
            var x = new XMLHttpRequest();
            x.open('POST', %s);
            x.setRequestHeader('Content-Type', 'application/json; charset=UTF-8');
            x.setRequestHeader('X-Requested-With', 'XMLHttpRequest');
            x.send(%s);
            """
            % (json.dumps(self.API), json.dumps(self.QUERY_BODY))
        )
        for _ in range(20):
            ctx.advance(20)

    def _submit_query(
        self,
        signed_url: str,
        signed_header: str,
        seed_o: str,
        seed_p: str,
    ) -> requests.Response:
        headers = {
            "sec-ch-ua-platform": '"Windows"',
            "referer": self.PAGE,
            "accept-language": "zh-CN",
            "sec-ch-ua": (
                '"Not-A.Brand";v="99", "Google Chrome";v="156", '
                '"Chromium";v="156"'
            ),
            "sec-ch-ua-mobile": "?0",
            "x-requested-with": "XMLHttpRequest",
            "user-agent": self.UA,
            "accept": "application/json, text/javascript, */*; q=0.01",
            "content-type": "application/json; charset=UTF-8",
            "cw2qEsfh": signed_header,
            "cookie": "CKvDhNH2GZibO=%s; CKvDhNH2GZibP=%s" % (seed_o, seed_p),
        }
        response = requests.post(
            signed_url,
            data=self.QUERY_BODY,
            headers=headers,
            timeout=20,
        )
        print("status:", response.status_code)
        return response

    def _decrypt_response(self, ctx, body: str) -> None:
        payload = body
        if body.startswith('"'):
            try:
                payload = json.loads(body)
            except Exception:
                pass
        try:
            if ctx.eval("typeof CaData_KXC") != "function":
                return
            decrypted = ctx.eval(
                "(function(){try{return String(CaData_KXC(%s));}"
                "catch(e){return 'ERR '+e;}})()" % json.dumps(payload)
            )
            print("decrypted:", decrypted)
            if ctx.eval("typeof MuData_KXC") == "function":
                inner = ctx.eval(
                    "(function(){try{return String(MuData_KXC(%s));}"
                    "catch(e){return 'ERR '+e;}})()" % json.dumps(decrypted)
                )
                print("mu:", inner)
                try:
                    print("json:", json.loads(inner))
                except Exception:
                    pass
            try:
                plain = ctx.eval(
                    "(function(){var s=atob(%s);var a=new Uint8Array("
                    "s.length);for(var i=0;i<s.length;i++)a[i]="
                    "s.charCodeAt(i);return new TextDecoder('utf-8')"
                    ".decode(a);})()" % json.dumps(decrypted)
                )
                print("plain:", plain)
                try:
                    print("plain json:", json.loads(plain))
                except Exception:
                    pass
            except Exception:
                pass
        except Exception as exc:
            print("decrypt err:", exc)
        finally:
            print("body:", body)


if __name__ == "__main__":
    CustomsExample().run()
