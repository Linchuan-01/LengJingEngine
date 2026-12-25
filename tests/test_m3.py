"""M3 tests: crypto, canvas, WebGL, audio, misc browser surface."""

import os
import sys

OUT_DIR = (
    os.environ.get("LENGJING_ENGINE_OUT")
    or (sys.argv[1] if len(sys.argv) > 1 else r"E:\SoftWare\chromium-156.0.8078.47.1\src\out\Mirage")
)
sys.path.insert(0, OUT_DIR)

import LengJingEngine  # noqa: E402


def drain(ctx, rounds=3):
    for _ in range(rounds):
        ctx.advance(0)


def test_crypto():
    with LengJingEngine.Runtime() as rt:
        ctx = rt.new_context()
        ctx.eval("""
          window.R = {};
          function hex(b) {
            return Array.from(new Uint8Array(b)).map(x => x.toString(16).padStart(2,'0')).join('');
          }
          crypto.subtle.digest('SHA-256', 'abc').then(b => R.sha256 = hex(b));
          crypto.subtle.importKey('raw', 'secret', {name:'HMAC', hash:{name:'SHA-256'}}, false, ['sign'])
            .then(k => crypto.subtle.sign({name:'HMAC'}, k, 'message'))
            .then(b => R.hmac = hex(b));
          crypto.subtle.deriveBits({name:'PBKDF2', salt:'salt', iterations:1, hash:{name:'SHA-256'}}, 'password', 256)
            .then(b => R.pbkdf2 = hex(b));
          crypto.subtle.importKey('raw', new Uint8Array(32), {name:'AES-GCM'}, false, ['encrypt','decrypt'])
            .then(k => crypto.subtle.encrypt({name:'AES-GCM', iv:new Uint8Array(12)}, k, 'hello'))
            .then(c => R.aesLen = c.byteLength);
        """)
        drain(ctx)
        r = ctx.eval("R")
        print("crypto:", r)
        assert r["sha256"] == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"
        assert r["pbkdf2"] == "120fb6cffcf8b32c43e7225256c4f837a86548c92ccc35480805987cb70be17b"
        assert len(r["hmac"]) == 64
        assert r["aesLen"] == 5 + 16
        ctx.close()


def test_canvas():
    with LengJingEngine.Runtime() as rt:
        ctx = rt.new_context()
        ctx.eval("""
          window.C = {};
          var c = document.createElement('canvas');
          c.width = 200; c.height = 100;
          var g = c.getContext('2d');
          g.fillStyle = 'red';
          g.fillRect(0, 0, 50, 50);
          g.font = '14px Arial';
          g.fillText('hello', 10, 20);
          C.data = c.toDataURL('image/png');
          C.metrics = g.measureText('hello').width;
          C.image = g.getImageData(0, 0, 10, 10);
          C.imageLen = C.image.data.length;
          C.same = (c.getContext('2d') === g);
        """)
        c = ctx.eval("C")
        print("canvas:", {k: (v if k != "data" else v[:30]) for k, v in c.items()})
        assert c["data"].startswith("data:image/png;base64,")
        assert c["metrics"] == 35.0
        assert c["imageLen"] == 400
        assert c["same"] is True
        ctx.close()


def test_webgl():
    with LengJingEngine.Runtime() as rt:
        ctx = rt.new_context()
        ctx.eval("""
          window.G = {};
          var c = document.createElement('canvas');
          var gl = c.getContext('webgl');
          G.vendor = gl.getParameter(gl.VENDOR);
          G.renderer = gl.getParameter(gl.RENDERER);
          G.maxTexture = gl.getParameter(gl.MAX_TEXTURE_SIZE);
          var ext = gl.getExtension('WEBGL_debug_renderer_info');
          G.unmaskedVendor = gl.getParameter(ext.UNMASKED_VENDOR_WEBGL);
          G.unmaskedRenderer = gl.getParameter(ext.UNMASKED_RENDERER_WEBGL);
          G.extensions = gl.getSupportedExtensions().length;
          G.precision = gl.getShaderPrecisionFormat(gl.VERTEX_SHADER, gl.HIGH_FLOAT);
          G.precisionMedium = gl.getShaderPrecisionFormat(gl.FRAGMENT_SHADER, gl.MEDIUM_FLOAT);
          G.precisionInt = gl.getShaderPrecisionFormat(gl.VERTEX_SHADER, gl.LOW_INT);
          G.extParallel = !!gl.getExtension('KHR_parallel_shader_compile');
          G.sab = typeof SharedArrayBuffer;
          G.attrs = gl.getContextAttributes();
        """)
        g = ctx.eval("G")
        print("webgl:", g)
        assert "WebKit" in g["vendor"] or "WebGL" in g["vendor"]
        assert "ANGLE" in g["unmaskedRenderer"]
        assert g["maxTexture"] == 16384
        assert g["extensions"] == 35, g["extensions"]
        assert g["precision"]["precision"] == 23
        assert g["precisionMedium"]["precision"] == 23
        assert g["precisionInt"]["rangeMin"] == 31
        assert g["extParallel"] is True
        assert g["sab"] == "undefined"
        assert g["attrs"]["antialias"] is True
        ctx.close()


def test_audio():
    with LengJingEngine.Runtime() as rt:
        ctx = rt.new_context()
        ctx.eval("""
          window.A = {};
          var ctx2 = new OfflineAudioContext(1, 4410, 44100);
          var osc = ctx2.createOscillator();
          var comp = ctx2.createDynamicsCompressor();
          var gain = ctx2.createGain();
          osc.connect(comp); comp.connect(gain); gain.connect(ctx2.destination);
          osc.start(0);
          ctx2.startRendering().then(b => {
            A.length = b.length;
            A.rate = b.sampleRate;
            A.channel = b.getChannelData(0).length;
          });
          var ac = new AudioContext();
          A.state = ac.state;
          A.sampleRate = ac.sampleRate;
          A.analyser = !!ac.createAnalyser();
        """)
        drain(ctx, 5)
        a = ctx.eval("A")
        print("audio:", a)
        assert a["length"] == 4410
        assert a["rate"] == 44100
        assert a["channel"] == 4410
        assert a["state"] == "running"
        assert a["sampleRate"] == 44100
        assert a["analyser"] is True
        ctx.close()


def test_misc():
    with LengJingEngine.Runtime() as rt:
        ctx = rt.new_context()
        assert ctx.eval("btoa('hello')") == "aGVsbG8="
        assert ctx.eval("atob('aGVsbG8=')") == "hello"
        assert ctx.eval("new TextDecoder().decode(new TextEncoder().encode('hi'))") == "hi"
        assert ctx.eval("typeof chrome.loadTimes") == "function"
        assert ctx.eval("chrome.loadTimes().connectionInfo") == "h2"
        assert ctx.eval("navigator.plugins.length") == 5
        assert ctx.eval("navigator.mimeTypes.length") == 2
        ctx.close()


def test_extra_apis():
    with LengJingEngine.Runtime() as rt:
        ctx = rt.new_context()
        ctx.eval("""
          window.X = {};
          var u = new URL('/a?b=1#c', 'https://x.test/base/');
          X.href = u.href; X.origin = u.origin; X.path = u.pathname;
          X.search = u.search; X.hash = u.hash;
          X.params = new URLSearchParams('a=1&b=2').toString();
          X.paramA = new URLSearchParams('a=1&b=2').get('a');
          X.header = new Headers({'X-Test':'1'}).get('x-test');
          X.plugins = Object.prototype.toString.call(navigator.plugins);
          X.mimeTypes = Object.prototype.toString.call(navigator.mimeTypes);
          X.pluginNamed = navigator.plugins.namedItem('PDF Viewer').name;
          X.pluginMissing = navigator.plugins.namedItem('NotAPlugin');
          X.hev = typeof navigator.userAgentData.getHighEntropyValues;
          X.connection = typeof navigator.connection.addEventListener;
          X.storage = typeof navigator.storage.estimate;
          X.sameUa = navigator.userAgentData === navigator.userAgentData;
          X.match = matchMedia('(min-width: 100px)').matches;
          X.fonts = document.fonts.check('12px Arial');
          X.defaultView = document.defaultView === window;
          X.signal = Object.prototype.toString.call(new AbortController().signal);
          navigator.userAgentData.getHighEntropyValues(['platform'])
              .then(v => X.hevPlatform = v.platform);
          fetch('/x').then(r => { X.status = r.status; return r.text(); })
              .then(t => X.body = t);
        """)
        drain(ctx, 8)
        x = ctx.eval("X")
        print("extra:", x)
        assert x["href"] == "https://x.test/a?b=1#c"
        assert x["origin"] == "https://x.test"
        assert x["path"] == "/a"
        assert x["search"] == "?b=1"
        assert x["hash"] == "#c"
        assert x["params"] == "a=1&b=2"
        assert x["paramA"] == "1"
        assert x["header"] == "1"
        assert x["plugins"] == "[object PluginArray]"
        assert x["mimeTypes"] == "[object MimeTypeArray]"
        assert x["pluginNamed"] == "PDF Viewer"
        assert x["pluginMissing"] is None
        assert x["hev"] == "function"
        assert x["connection"] == "function"
        assert x["storage"] == "function"
        assert x["sameUa"] is True
        assert x["match"] is True
        assert x["fonts"] is True
        assert x["defaultView"] is True
        assert x["signal"] == "[object AbortSignal]"
        assert x["hevPlatform"] == "Windows"
        assert x["status"] == 200
        assert x["body"] == ""
        ctx.close()


def test_indexeddb():
    with LengJingEngine.Runtime() as rt:
        ctx = rt.new_context()
        ctx.eval("""
          window.I = {log: []};
          I.tag = Object.prototype.toString.call(indexedDB);
          I.inst = indexedDB instanceof IDBFactory;
          var first = indexedDB.open('vdb', 1);
          I.log.push('first:' + first.readyState);
          var second = indexedDB.open('vdb', 1);
          first.onupgradeneeded = function(e) {
            I.log.push('upgrade:' + e.oldVersion + ':' + e.newVersion);
            I.store = e.target.result.createObjectStore('rec', {keyPath: 'name'});
          };
          first.onsuccess = function(e) {
            I.log.push('firstok:' + e.target.result.name + ':' + e.target.result.version);
          };
          second.onsuccess = function(e) {
            I.log.push('secondok');
            var db = e.target.result;
            I.db = db;
            var put = db.transaction(['rec'], 'readwrite').objectStore('rec')
              .put({name: 'k', value: 'v'});
            put.onsuccess = function() {
              var get = db.transaction(['rec']).objectStore('rec').get('k');
              get.onsuccess = function(ge) {
                I.value = ge.target.result.value;
                I.log.push('got:' + ge.target.result.name);
              };
            };
          };
          setTimeout(function(){}, 0);
        """)
        for _ in range(6):
            ctx.advance(10)
        r = ctx.eval("I")
        print("indexeddb:", r)
        assert r["tag"] == "[object IDBFactory]"
        assert r["inst"] is True
        assert r["log"][0] == "first:pending"
        assert r["log"][1].startswith("upgrade:0:1")
        assert "secondok" in r["log"]
        assert r["value"] == "v"
        assert ctx.eval("Object.prototype.toString.call(I.db)") == "[object IDBDatabase]"
        ctx.close()


def main():
    test_crypto()
    test_canvas()
    test_webgl()
    test_audio()
    test_misc()
    test_extra_apis()
    test_indexeddb()
    print("\nM3 OK")


if __name__ == "__main__":
    main()
