"""M2 tests: DOM, selectors, page.load, events, trusted input, XHR/netLog."""

import os
import sys

OUT_DIR = (
    os.environ.get("LENGJING_ENGINE_OUT")
    or (sys.argv[1] if len(sys.argv) > 1 else r"E:\SoftWare\chromium-156.0.8078.47.1\src\out\Mirage")
)
sys.path.insert(0, OUT_DIR)

import LengJingEngine  # noqa: E402


def new_ctx(rt, url="https://example.com/"):
    ctx = rt.new_context(url=url)
    ctx.eval("""
      document.documentElement.innerHTML =
        '<head><title>T</title></head><body>' +
        '<div id="app" class="a b"><span class="item">x</span><span class="item">y</span></div>' +
        '</body>';
    """)
    return ctx


def test_dom():
    with LengJingEngine.Runtime() as rt:
        ctx = new_ctx(rt)
        assert ctx.eval("document.title") == "T"
        assert ctx.eval("document.compatMode") == "CSS1Compat"
        assert ctx.eval("document.hasOwnProperty('createElement')") is False
        assert ctx.eval("'createElement' in Object.getPrototypeOf(document)") is True
        assert ctx.eval("document instanceof Document") is True
        assert ctx.eval("document instanceof HTMLDocument") is True
        assert ctx.eval("document.getElementById('app').id") == "app"
        assert ctx.eval("document.querySelectorAll('.item').length") == 2
        assert ctx.eval("document.querySelector('#app > span').textContent") == "x"
        assert ctx.eval("document.querySelectorAll('div span').length") == 2
        ctx.eval("""
          var d = document.createElement('div');
          d.id = 'new'; d.className = 'x y';
          d.setAttribute('data-k', 'v');
          d.innerHTML = '<b>hi</b>';
          document.body.appendChild(d);
          d.style.cssText = 'color:red;font-size:16px';
          window.__d = d;
        """)
        assert ctx.eval("__d.getAttribute('data-k')") == "v"
        assert ctx.eval("__d.className") == "x y"
        assert ctx.eval("__d.classList.contains('x')") is True
        assert ctx.eval("__d.style.getPropertyValue('color')") == "red"
        assert ctx.eval("__d.querySelector('b').textContent") == "hi"
        assert ctx.eval("document.body.contains(__d)") is True
        ctx.close()


def test_page_load():
    with LengJingEngine.Runtime() as rt:
        ctx = rt.new_context(url="https://site.test/page")
        ctx.eval("""
          window.LOG = [];
          window.__lengjing__.page.load({
            baseURL: 'https://site.test/page',
            html: '<html><head><title>P</title>' +
                  '<script>window.LOG.push("head:" + document.readyState);</script>' +
                  '<script src="/ext.js"></script></head><body>' +
                  '<div id="b">B</div>' +
                  '<script>window.LOG.push("body:" + document.getElementById("b").textContent);' +
                  'document.addEventListener("DOMContentLoaded", () => LOG.push("dcl"));' +
                  'window.addEventListener("load", () => LOG.push("load"));</script>' +
                  '</body></html>',
            resources: {'https://site.test/ext.js': 'window.LOG.push("ext");'},
            headers: [['set-cookie', 'sid=abc; path=/'], ['content-type', 'text/html']]
          });
        """)
        log = ctx.eval("LOG")
        print("page.load log:", log)
        assert log[0] == "head:loading", log
        assert "ext" in log, log
        assert "body:B" in log, log
        assert "dcl" in log, log
        assert "load" in log, log
        assert ctx.eval("document.URL") == "https://site.test/page"
        assert "sid=abc" in ctx.eval("document.cookie")
        assert ctx.eval("document.getElementById('b').textContent") == "B"
        ctx.close()


def test_document_write():
    with LengJingEngine.Runtime() as rt:
        ctx = new_ctx(rt)
        ctx.eval("document.open(); document.write('<div id=\"w\">W</div>'); document.close();")
        assert ctx.eval("document.getElementById('w').textContent") == "W"
        ctx.close()


def test_events():
    with LengJingEngine.Runtime() as rt:
        ctx = new_ctx(rt)
        ctx.eval("""
          window.EV = [];
          document.getElementById('app').addEventListener('click', e =>
            EV.push(['target', e.target.id, e.isTrusted]));
          document.body.addEventListener('click', e =>
            EV.push(['body', e.currentTarget.tagName, e.isTrusted]));
          document.getElementById('app').dispatchEvent(new Event('click', {bubbles: true}));
        """)
        ev = ctx.eval("EV")
        print("events:", ev)
        assert ev[0][0] == "target" and ev[0][1] == "app" and ev[0][2] is False
        assert ev[1][0] == "body" and ev[1][1] == "BODY"
        ctx.close()


def test_trusted_input():
    with LengJingEngine.Runtime() as rt:
        ctx = new_ctx(rt)
        ctx.eval("""
          window.EV = [];
          document.addEventListener('pointerdown', e => EV.push({
            type: e.type, trusted: e.isTrusted, x: e.clientX, y: e.clientY,
            id: e.pointerId, target: e.target.tagName
          }));
          document.addEventListener('mousemove', e => EV.push({
            type: e.type, trusted: e.isTrusted, mx: e.movementX
          }));
          __lengjing__.input.dispatchPointerEvent({
            type: 'pointerdown', target: document.body,
            clientX: 10, clientY: 20, pointerId: 7, pointerType: 'mouse',
            isPrimary: true, button: 0, buttons: 1
          });
          __lengjing__.input.dispatchMouseEvent({
            type: 'mousemove', target: document,
            clientX: 30, clientY: 40, movementX: 20, movementY: 20,
            button: 0, buttons: 1
          });
        """)
        ev = ctx.eval("EV")
        print("input:", ev)
        assert ev[0]["trusted"] is True
        assert ev[0]["x"] == 10 and ev[0]["y"] == 20 and ev[0]["id"] == 7
        assert ev[1]["trusted"] is True and ev[1]["mx"] == 20
        ctx.close()


def test_xhr():
    with LengJingEngine.Runtime() as rt:
        ctx = new_ctx(rt)
        ctx.eval("""
          __lengjing__.netLog.entries.length = 0;
          var xhr = new XMLHttpRequest();
          xhr.open('POST', 'https://api.test/q?x=1', true);
          xhr.setRequestHeader('Content-Type', 'application/json');
          xhr.send('{"a":1}');
        """)
        entries = ctx.eval("__lengjing__.netLog.entries")
        print("xhr entries:", entries)
        assert len(entries) == 1
        entry = entries[0]
        assert entry["method"] == "POST"
        assert entry["url"] == "https://api.test/q?x=1"
        assert entry["headers"]["Content-Type"] == "application/json"
        assert entry["body"] == '{"a":1}'

        shape = ctx.eval("""(function() {
          var p = XMLHttpRequest.prototype;
          return {
            tag: Object.prototype.toString.call(p),
            sendLen: p.send.length,
            openNative: Function.prototype.toString.call(p.open).indexOf('[native code]') !== -1
          };
        })()""")
        print("xhr shape:", shape)
        assert shape["tag"] == "[object XMLHttpRequest]", shape
        assert shape["sendLen"] == 0, shape
        assert shape["openNative"] is True

        ctx.eval("""
          var orig = XMLHttpRequest.prototype.open;
          XMLHttpRequest.prototype.open = function(m, u) {
            arguments[1] = u + '&hooked=1';
            return orig.apply(this, arguments);
          };
          var x = new XMLHttpRequest();
          x.open('GET', 'https://api.test/hook', true);
          x.send();
        """)
        entries = ctx.eval("__lengjing__.netLog.entries")
        assert entries[-1]["url"].endswith("&hooked=1"), entries[-1]
        ctx.close()


def test_detached_node_lifetime():
    with LengJingEngine.Runtime() as rt:
        ctx = new_ctx(rt)
        ctx.eval("""
          window.HOST = document.createElement('div');
          HOST.innerHTML = '<p id="keep">hello</p><b>second</b>';
          window.KEEP = HOST.firstChild;
          var frag = document.createDocumentFragment();
          var box = document.createElement('div');
          frag.appendChild(box);
          box.innerHTML = "<b id='inner'>x</b>";
          window.INNER = box.firstChild;
          box.textContent = '';
          frag.textContent = '';
          HOST.textContent = 'gone';
          window.AFTER = {
            parent: KEEP.parentNode, nodeType: KEEP.nodeType,
            doc: KEEP.ownerDocument === document,
            text: KEEP.textContent, tag: KEEP.tagName,
            innerParent: INNER.parentNode, innerText: INNER.textContent,
            hostText: HOST.textContent
          };
          document.body.appendChild(KEEP);
          window.REPARENT = KEEP.parentNode === document.body;
        """)
        after = ctx.eval("AFTER")
        print("detached lifetime:", after)
        assert after["parent"] is None, after
        assert after["nodeType"] == 1, after
        assert after["doc"] is True, after
        assert after["text"] == "hello", after
        assert after["tag"] == "P", after
        assert after["innerParent"] is None, after
        assert after["innerText"] == "x", after
        assert after["hostText"] == "gone", after
        assert ctx.eval("REPARENT") is True
        ctx.close()


def test_cookie():
    with LengJingEngine.Runtime() as rt:
        ctx = new_ctx(rt)
        ctx.eval("document.cookie = 'a=1; path=/'; document.cookie = 'b=2; path=/'")
        cookie = ctx.eval("document.cookie")
        assert "a=1" in cookie and "b=2" in cookie, cookie
        ctx.eval("document.cookie = 'a=; max-age=0'")
        assert "a=1" not in ctx.eval("document.cookie")
        ctx.close()


def test_element_props():
    with LengJingEngine.Runtime() as rt:
        ctx = new_ctx(rt)
        props = ctx.eval("""(function() {
          var f = document.createElement('form');
          var a = document.createElement('a');
          var i = document.createElement('iframe');
          var detachedNull = i.contentWindow === null;
          var img = document.createElement('img');
          var input = document.createElement('input');
          a.setAttribute('href', '/_raylink');
          i.setAttribute('src', '/frame.html');
          img.setAttribute('src', '/x.png');
          input.setAttribute('value', 'v');
          document.body.appendChild(i);
          return {
            submit: typeof f.submit,
            action: f.action,
            method: f.method,
            href: a.href,
            iframeSrc: i.src,
            detachedNull: detachedNull,
            cw: typeof i.contentWindow,
            cd: typeof i.contentDocument,
            cdWrite: typeof i.contentDocument.write,
            sameDoc: i.contentWindow.document === i.contentDocument,
            imgSrc: img.src,
            imgComplete: img.complete,
            inputValue: input.value,
          };
        })()""")
        print("element props:", props)
        assert props["submit"] == "function"
        assert props["action"] == "https://example.com/"
        assert props["method"] == "get"
        assert props["href"] == "https://example.com/_raylink"
        assert props["iframeSrc"] == "https://example.com/frame.html"
        assert props["detachedNull"] is True
        assert props["cw"] == "object" and props["cd"] == "object"
        assert props["cdWrite"] == "function"
        assert props["sameDoc"] is True
        assert props["imgSrc"] == "https://example.com/x.png"
        assert props["imgComplete"] is True
        assert props["inputValue"] == "v"
        ctx.close()


def test_html_all():
    with LengJingEngine.Runtime() as rt:
        ctx = rt.new_context(url="https://example.com/")
        assert ctx.eval("typeof document.all") == "undefined"
        assert ctx.eval("document.all === undefined") is False
        assert ctx.eval("!!document.all") is False
        assert ctx.eval("Object.prototype.toString.call(document.all)") == "[object HTMLAllCollection]"
        assert ctx.eval("document.all instanceof HTMLAllCollection") is True
        assert ctx.eval("document.all.length") == 3
        assert ctx.eval("typeof document.all.item") == "function"
        assert ctx.eval("typeof document.all.namedItem") == "function"
        ctx.close()


def test_cookie_header():
    with LengJingEngine.Runtime() as rt:
        ctx = rt.new_context(url="https://example.com/")
        ctx.expose({"baseURL": "https://example.com/", "html": "<html></html>",
                    "headers": [["Set-Cookie", "srv=1; Path=/; HttpOnly"]],
                    "resources": {}}, "s1")
        ctx.eval("window.__lengjing__.page.load(window.__lengjing__.data.s1)")
        assert "srv=1" not in ctx.eval("document.cookie")
        header = ctx.eval("window.__lengjing__.cookieHeader()")
        assert "srv=1" in header, header
        ctx.close()


def main():
    test_dom()
    test_page_load()
    test_document_write()
    test_events()
    test_trusted_input()
    test_xhr()
    test_detached_node_lifetime()
    test_cookie()
    test_element_props()
    test_html_all()
    test_cookie_header()
    print("\nM2 OK")


if __name__ == "__main__":
    main()
