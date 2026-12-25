"""M0 smoke tests for LengJingEngine.

Run with the built extension on sys.path:
    python tests/test_m0.py [path/to/out/Mirage]
"""

import os
import sys
import threading

OUT_DIR = (
    os.environ.get("LENGJING_ENGINE_OUT")
    or (sys.argv[1] if len(sys.argv) > 1 else r"E:\SoftWare\chromium-156.0.8078.47.1\src\out\Mirage")
)
sys.path.insert(0, OUT_DIR)

import LengJingEngine  # noqa: E402


def check(name, actual, expected):
    if actual != expected:
        raise AssertionError(f"{name}: expected {expected!r}, got {actual!r}")
    print(f"ok  {name}: {actual!r}")


def test_fingerprint():
    fp = LengJingEngine.Fingerprint.chrome156_win64()
    data = fp.to_dict()
    assert data["navigator"]["hardwareConcurrency"] == 8
    assert data["screen"]["width"] == 1920
    assert isinstance(fp.validate(), list)

    merged = fp.merge(
        {
            "navigator": {"language": "en-US", "languages": ["en-US", "en"]},
            "screen": {"width": 1440, "height": 900},
        }
    )
    m = merged.to_dict()
    check("merge.language", m["navigator"]["language"], "en-US")
    check("merge.screen.width", m["screen"]["width"], 1440)
    check("merge.keeps.ua", m["navigator"]["userAgent"], data["navigator"]["userAgent"])
    check("merge.keeps.height", m["screen"]["height"], 900)
    check("merge.keeps.depth", m["screen"]["colorDepth"], 24)


def test_runtime():
    rt = LengJingEngine.Runtime(
        fingerprint={
            "navigator": {"userAgent": "Mozilla/5.0 TestBot/1.0"},
            "location": {"href": "https://m.jd.com/"},
        },
        config={"timezone": "Asia/Shanghai"},
    )
    ctx = rt.new_context(url="https://m.jd.com/")
    check("eval.int", ctx.eval("1 + 2"), 3)
    check("eval.string", ctx.eval("'ok'"), "ok")
    check("eval.bool", ctx.eval("true"), True)
    check("eval.null", ctx.eval("null"), None)
    check("eval.array", ctx.eval("[1, 2, 3]"), [1, 2, 3])
    check("eval.object", ctx.eval("({a: 1, b: 'x'})"), {"a": 1, "b": "x"})
    check("eval.ua", ctx.eval("navigator.userAgent"), "Mozilla/5.0 TestBot/1.0")
    check("eval.location", ctx.eval("location.href"), "https://m.jd.com/")
    check("eval.document.URL", ctx.eval("document.URL"), "https://m.jd.com/")
    check("eval.window.self", ctx.eval("window === self"), True)
    check("eval.devicePixelRatio", ctx.eval("window.devicePixelRatio"), 1.0)
    check("eval.screen.width", ctx.eval("screen.width"), 1920)
    check("eval.innerWidth", ctx.eval("innerWidth"), 1920)

    ctx.eval("document.cookie = 'a=1; path=/'")
    check("cookie", ctx.eval("document.cookie"), "a=1")

    ctx.eval("document.documentElement.innerHTML = '<div id=\"x\">hi</div>'")
    check(
        "documentElement.innerHTML.contains",
        '<div id="x">hi</div>' in ctx.eval("document.documentElement.innerHTML"),
        True,
    )

    ctx.eval("localStorage.setItem('k', 'v')")
    check("localStorage", ctx.eval("localStorage.getItem('k')"), "v")
    ctx.eval("sessionStorage.setItem('s', '2')")
    check("sessionStorage", ctx.eval("sessionStorage.getItem('s')"), "2")
    check("localStorage.separate", ctx.eval("localStorage.getItem('s')"), None)

    check("crypto.uuid.length", len(ctx.eval("crypto.randomUUID()")), 36)
    check(
        "crypto.getRandomValues",
        ctx.eval("(function(){var a=new Uint8Array(8); crypto.getRandomValues(a); return a.length})()"),
        8,
    )

    try:
        ctx.eval("throw new Error('boom')")
        raise AssertionError("expected JSError")
    except LengJingEngine.JSError as exc:
        assert "boom" in str(exc), exc
        print(f"ok  js_error: {exc}")

    ctx.close()
    try:
        ctx.eval("1")
        raise AssertionError("expected closed context error")
    except RuntimeError as exc:
        print(f"ok  closed_context: {exc}")

    rt.close()
    print("ok  runtime.closed")


def test_multi_context():
    with LengJingEngine.Runtime() as rt:
        a = rt.new_context(url="https://a.example/")
        b = rt.new_context(url="https://b.example/")
        a.eval("var marker = 'A'")
        b.eval("var marker = 'B'")
        check("context.a.marker", a.eval("marker"), "A")
        check("context.b.marker", b.eval("marker"), "B")
        check("context.a.location", a.eval("location.hostname"), "a.example")
        check("context.b.location", b.eval("location.hostname"), "b.example")
        a.close()
        b.close()


def test_threads():
    results = []
    lock = threading.Lock()

    def worker(i):
        with LengJingEngine.Runtime(
            fingerprint={"navigator": {"userAgent": f"ThreadBot/{i}"}}
        ) as rt:
            ctx = rt.new_context()
            ua = ctx.eval("navigator.userAgent")
            total = ctx.eval("Array.from({length: 1000}, (_, i) => i).reduce((a, b) => a + b, 0)")
            with lock:
                results.append((ua, total))
            ctx.close()

    threads = [threading.Thread(target=worker, args=(i,)) for i in range(4)]
    for t in threads:
        t.start()
    for t in threads:
        t.join()
    assert len(results) == 4
    assert all(total == 499500 for _, total in results)
    assert sorted(ua for ua, _ in results) == [f"ThreadBot/{i}" for i in range(4)]
    print("ok  threads: 4/4")


def main():
    test_fingerprint()
    test_runtime()
    test_multi_context()
    test_threads()
    print("\nM0 OK")


if __name__ == "__main__":
    main()
