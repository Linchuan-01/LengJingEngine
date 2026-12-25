"""M1 tests: event loop, expose, wrapNative, MessageChannel, shapes."""

import os
import sys

OUT_DIR = (
    os.environ.get("LENGJING_ENGINE_OUT")
    or (sys.argv[1] if len(sys.argv) > 1 else r"E:\SoftWare\chromium-156.0.8078.47.1\src\out\Mirage")
)
sys.path.insert(0, OUT_DIR)

import LengJingEngine  # noqa: E402


def test_timers():
    with LengJingEngine.Runtime() as rt:
        ctx = rt.new_context()
        ctx.eval("""
            var log = [];
            var id = setInterval(() => log.push('i'), 50);
            setTimeout(() => log.push('t100'), 100);
            setTimeout(() => log.push('t0'), 0);
            setTimeout((a, b) => log.push('args:' + (a + b)), 0, 1, 2);
            Promise.resolve().then(() => log.push('promise'));
            queueMicrotask(() => log.push('micro'));
            setTimeout(() => clearInterval(id), 120);
        """)
        ctx.advance(0)
        log0 = ctx.eval("log")
        print("log0:", log0)
        assert log0.index("promise") < log0.index("t0"), log0
        assert log0.index("micro") < log0.index("t0"), log0
        assert "args:3" in log0, log0

        ctx.advance(200)
        log1 = ctx.eval("log")
        print("log1:", log1)
        assert "t100" in log1
        assert log1.count("i") == 2, log1
        ctx.close()


def test_js_sleep():
    with LengJingEngine.Runtime() as rt:
        ctx = rt.new_context()
        ctx.eval("""
          var log = [];
          setTimeout(() => log.push('x'), 100);
          __lengjing__.eventLoop.sleep(100);
        """)
        assert ctx.eval("log") == ["x"]
        ctx.close()


def test_performance():
    with LengJingEngine.Runtime() as rt:
        ctx = rt.new_context()
        t0 = ctx.eval("performance.now()")
        ctx.advance(100)
        t1 = ctx.eval("performance.now()")
        assert t1 - t0 >= 100, (t0, t1)
        origin = ctx.eval("performance.timeOrigin")
        epoch = ctx.eval("Date.now()")
        assert origin > 1.5e12, origin
        assert abs((origin + t1) - epoch) < 5000, (origin, t1, epoch)
        nav_start = ctx.eval("performance.timing.navigationStart")
        assert nav_start > 1.5e12, nav_start
        assert abs(nav_start - origin) < 10, (nav_start, origin)
        ctx.close()


def test_expose():
    with LengJingEngine.Runtime() as rt:
        ctx = rt.new_context()

        def add(a, b):
            return a + b

        def get(url):
            return {"url": url, "ok": True}

        def boom():
            raise ValueError("boom")

        ctx.expose(add)
        ctx.expose(get=get)
        ctx.expose({"x": 1, "n": [1, 2]}, "cfg")
        ctx.expose(boom)

        assert ctx.eval("__lengjing__.data.add(2, 3)") == 5
        assert ctx.eval("__lengjing__.data.get('u').ok") is True
        assert ctx.eval("__lengjing__.data.cfg.x") == 1
        assert ctx.eval("__lengjing__.data.cfg.n") == [1, 2]

        # exposed function called from a timer callback (GIL re-acquire path)
        ctx.eval("var log = []; setTimeout(() => log.push(__lengjing__.data.add(4, 5)), 0)")
        ctx.advance(0)
        assert ctx.eval("log") == [9]

        try:
            ctx.eval("__lengjing__.data.boom()")
            raise AssertionError("expected JSError")
        except LengJingEngine.JSError as exc:
            assert "boom" in str(exc), exc
        ctx.close()


def test_wrap_native():
    with LengJingEngine.Runtime() as rt:
        ctx = rt.new_context()
        ctx.eval("""
          var f = __lengjing__.wrapNative(function(a, b) { return a * b; }, 'mul');
          var F = __lengjing__.wrapNative(function() { this.a = 1; return {b: 2}; }, 'F');
          var G = __lengjing__.wrapNative(function() { this.a = 1; }, 'G');
          window.__o = new F();
          window.__g = new G();
        """)
        assert ctx.eval("f(6, 7)") == 42
        assert ctx.eval("f.name") == "mul"
        text = ctx.eval("Function.prototype.toString.call(f)")
        assert "[native code]" in text, text
        assert ctx.eval("__o.b") == 2
        assert ctx.eval("__o.a") is None
        assert ctx.eval("__g.a") == 1
        ctx.close()


def test_message_channel():
    with LengJingEngine.Runtime() as rt:
        ctx = rt.new_context()
        ctx.eval("""
          window.got = [];
          var mc = new MessageChannel();
          mc.port2.onmessage = e => got.push(e.data);
          mc.port1.postMessage('hello');
          mc.port1.postMessage({n: 2});

          window.got2 = [];
          var mc2 = new MessageChannel();
          mc2.port2.addEventListener('message', e => got2.push(e.data));
          mc2.port1.postMessage(7);
        """)
        ctx.advance(0)
        assert ctx.eval("got") == ["hello", {"n": 2}], ctx.eval("got")
        assert ctx.eval("got2") == [7], ctx.eval("got2")
        ctx.close()


def test_shape():
    with LengJingEngine.Runtime() as rt:
        ctx = rt.new_context()
        shape = ctx.eval("""(function() {
          const proto = Object.getPrototypeOf(navigator);
          const d = Object.getOwnPropertyDescriptor(proto, 'userAgent');
          return {
            ctor: proto.constructor.name,
            own: navigator.hasOwnProperty('userAgent'),
            enumerable: d.enumerable,
            configurable: d.configurable,
            hasGetter: typeof d.get === 'function',
            setterUndefined: d.set === undefined,
            getterNative: Function.prototype.toString.call(d.get).indexOf('[native code]') !== -1,
            timeoutNative: Function.prototype.toString.call(setTimeout).indexOf('[native code]') !== -1,
            tag: Object.prototype.toString.call(navigator),
            windowTag: Object.prototype.toString.call(window),
            keys: Object.keys(proto),
          };
        })()""")
        print("shape:", shape)
        assert shape["ctor"] == "Navigator"
        assert shape["own"] is False
        assert shape["enumerable"] is True
        assert shape["configurable"] is True
        assert shape["hasGetter"] is True
        assert shape["setterUndefined"] is True
        assert shape["getterNative"] is True
        assert shape["timeoutNative"] is True
        assert shape["tag"] == "[object Navigator]"
        assert shape["windowTag"] == "[object Window]"
        assert "userAgent" in shape["keys"]
        ctx.close()


def test_timezone():
    with LengJingEngine.Runtime() as rt:
        ctx = rt.new_context()
        tz = ctx.eval("Intl.DateTimeFormat().resolvedOptions().timeZone")
        offset = ctx.eval("new Date().getTimezoneOffset()")
        print("timezone:", tz, "offset:", offset)
        assert tz == "Asia/Shanghai", tz
        assert offset == -480, offset
        ctx.close()


def test_window_proto():
    with LengJingEngine.Runtime() as rt:
        ctx = rt.new_context()
        w = ctx.eval("""(function() {
          var p = Object.getPrototypeOf(window);
          return {
            protoCtor: p && p.constructor && p.constructor.name,
            protoTag: Object.prototype.toString.call(p),
            winCtor: window.constructor && window.constructor.name,
            inst: (window instanceof Window),
            tag: Object.prototype.toString.call(window),
            ownAdd: window.hasOwnProperty('addEventListener'),
            protoAdd: (function(){ var q = p; while (q) { if (q.hasOwnProperty('addEventListener')) return true; q = Object.getPrototypeOf(q); } return false; })(),
            propsTag: Object.prototype.toString.call(Object.getPrototypeOf(p))
          };
        })()""")
        print("window proto:", w)
        assert w["protoCtor"] == "Window", w
        assert w["protoTag"] == "[object Window]", w
        assert w["winCtor"] == "Window", w
        assert w["inst"] is True, w
        assert w["tag"] == "[object Window]", w
        assert w["ownAdd"] is False, w
        assert w["protoAdd"] is True, w
        assert w["propsTag"] == "[object WindowProperties]", w
        ctx.close()


def test_storage():
    with LengJingEngine.Runtime() as rt:
        ctx = rt.new_context()
        s = ctx.eval("""(function() {
          localStorage.setItem('a', '1');
          localStorage.b = '2';
          return {
            a: localStorage.a,
            b: localStorage.getItem('b'),
            keys: Object.keys(localStorage),
            len: localStorage.length,
            k0: localStorage.key(0),
            has: ('a' in localStorage),
            tag: Object.prototype.toString.call(localStorage),
            inst: (localStorage instanceof Storage)
          };
        })()""")
        print("storage:", s)
        assert s["a"] == "1"
        assert s["b"] == "2"
        assert s["keys"] == ["a", "b"], s["keys"]
        assert s["len"] == 2
        assert s["k0"] == "a"
        assert s["has"] is True
        assert s["tag"] == "[object Storage]"
        assert s["inst"] is True
        ctx.eval("delete localStorage.a")
        assert ctx.eval("localStorage.getItem('a')") is None
        ctx.eval("sessionStorage.setItem('x', '9')")
        assert ctx.eval("Object.keys(sessionStorage)") == ["x"]
        ctx.close()


def test_secure_context():
    with LengJingEngine.Runtime() as rt:
        insecure = rt.new_context(url="http://example.com/")
        secure = rt.new_context(url="https://example.com/")
        assert insecure.eval("isSecureContext") is False
        assert insecure.eval("typeof (crypto && crypto.subtle)") == "undefined"
        assert insecure.eval("typeof crypto.getRandomValues") == "function"
        assert secure.eval("isSecureContext") is True
        assert secure.eval("typeof (crypto && crypto.subtle)") == "object"
        insecure.close()
        secure.close()
    with LengJingEngine.Runtime(fingerprint={"window": {"isSecureContext": True}}) as rt:
        forced = rt.new_context(url="http://example.com/")
        assert forced.eval("isSecureContext") is True
        assert forced.eval("typeof (crypto && crypto.subtle)") == "object"
        forced.close()


def test_chrome_object():
    with LengJingEngine.Runtime() as rt:
        ctx = rt.new_context()
        c = ctx.eval("""(function() {
          return {
            keys: Object.keys(chrome),
            appInstalled: chrome.app.isInstalled,
            appKeys: Object.keys(chrome.app),
            getDetails: typeof chrome.app.getDetails,
            installNotInstalled: chrome.app.InstallState.NOT_INSTALLED,
            runCannot: chrome.app.RunningState.CANNOT_RUN,
            requestTime: chrome.loadTimes().requestTime,
            startE: chrome.csi().startE,
            pageT: chrome.csi().pageT,
          };
        })()""")
        print("chrome:", c)
        assert c["keys"] == ["loadTimes", "csi", "app"], c["keys"]
        assert c["appInstalled"] is False
        assert "getDetails" in c["appKeys"] and "InstallState" in c["appKeys"]
        assert c["getDetails"] == "function"
        assert c["installNotInstalled"] == "not_installed"
        assert c["runCannot"] == "cannot_run"
        assert c["requestTime"] > 1.5e9, c["requestTime"]
        assert c["startE"] > 1.5e12, c["startE"]
        assert c["pageT"] > 0
        ctx.close()


def test_navigation_intent():
    with LengJingEngine.Runtime() as rt:
        ctx = rt.new_context(url="http://example.com/page")
        assert ctx.eval("typeof Location") == "function"
        assert ctx.eval("location instanceof Location") is True
        ctx.eval("location.reload()")
        assert ctx.eval("window.__lengjing__.page.navigation().requested") is True
        assert ctx.eval("window.__lengjing__.page.navigation().url") == "http://example.com/page"
        ctx.eval("window.__lengjing__.page.clearNavigation()")
        assert ctx.eval("window.__lengjing__.page.navigation().requested") is False
        ctx.eval("location.assign('http://example.com/next')")
        assert ctx.eval("window.__lengjing__.page.navigation().url") == "http://example.com/next"
        ctx.close()


def test_navigator_surface():
    with LengJingEngine.Runtime() as rt:
        ctx = rt.new_context(url="http://example.com/")
        assert ctx.eval("typeof Navigator") == "function"
        assert ctx.eval("navigator instanceof Navigator") is True
        assert ctx.eval("typeof Screen") == "function"
        assert ctx.eval("screen instanceof Screen") is True
        assert ctx.eval("typeof navigator.userActivation") == "object"
        assert ctx.eval("navigator.userActivation.isActive") is False
        assert ctx.eval("navigator.userActivation.hasBeenActive") is False
        assert ctx.eval("document.domain") == "example.com"
        assert ctx.eval("document.referrer") == ""
        ctx.close()


def main():
    test_timers()
    test_js_sleep()
    test_performance()
    test_expose()
    test_wrap_native()
    test_message_channel()
    test_shape()
    test_timezone()
    test_window_proto()
    test_storage()
    test_secure_context()
    test_chrome_object()
    test_navigation_intent()
    test_navigator_surface()
    print("\nM1 OK")


if __name__ == "__main__":
    main()
