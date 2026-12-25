import json
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
DATA_DIR = Path(__file__).resolve().parent / "compat_data"

probe_spec = json.loads((DATA_DIR / "probe_spec.json").read_text(encoding="utf-8"))
navdefs = probe_spec["navdefs"]
missing = probe_spec["missing"]

real_missing = json.loads((DATA_DIR / "real_missing_win.json").read_text(encoding="utf-8"))
ident = re.compile(r"^[A-Za-z_$][A-Za-z0-9_$]*$")
win_fns = [k for k, v in real_missing.items() if v == "function" and ident.match(k)]
win_objs = [k for k, v in real_missing.items() if v == "object" and ident.match(k)]

cs = json.loads((DATA_DIR / "real_cs_iframe.json").read_text(encoding="utf-8"))
trace = json.loads((DATA_DIR / "real_cs_trace.json").read_text(encoding="utf-8"))
true_has = sorted({e[1] for e in trace["info"]["full"] if e[0] == "has" and e[2]})

def to_kebab(n):
    kb = re.sub(r"([a-z0-9])([A-Z])", r"\1-\2", n).lower()
    if kb.startswith("webkit-"):
        kb = "-" + kb
    if n == "cssFloat":
        kb = "float"
    return kb

supported = sorted(set(true_has) | set(cs["camelNames"]) |
                   {to_kebab(n) for n in cs["camelNames"] if not n.startswith("epub")} |
                   {"float", "cssFloat", "accent-color"})

data = {
    "winFns": win_fns,
    "winObjs": win_objs,
    "classes": missing,
    "navdefs": navdefs,
    "cssNums": cs["numericNames"],
    "cssNames": cs["camelNames"],
    "cssVals": cs["vals"],
    "cssSupported": supported,
}

iframe_js = (DATA_DIR / "iframe_shim.js").read_text(encoding="utf-8")
# Adapt iframe shim to captured wrap helper.
iframe_js = iframe_js.replace("(function(){", "(function(){", 1)
iframe_js = iframe_js.replace("__lengjing__.wrapNative", "wrap")
# Strip outer IIFE wrapper so it can be embedded inside bootstrap IIFE.
iframe_js = iframe_js.strip()
if iframe_js.startswith("(function(){"):
    iframe_js = iframe_js[len("(function(){"):]
if iframe_js.endswith("})();"):
    iframe_js = iframe_js[:-len("})();")]
elif iframe_js.endswith("})()"):
    iframe_js = iframe_js[:-len("})()")]

js = r"""
(function(){
  var T = window[__LENGJING_ENGINE_TOOL_LITERAL__];
  if (!T || typeof T.wrapNative !== 'function') return;
  var wrap = T.wrapNative;
  var data = __LENGJING_ENGINE_DATA__;

  function addFn(n){
    if (typeof window[n] !== 'undefined') return;
    var f;
    try { f = wrap(function(){}, n); } catch(e) { f = function(){}; }
    try { Object.defineProperty(window, n, {value: f, writable: true, configurable: true}); } catch(e) {}
  }
  function addObj(n){
    if (typeof window[n] !== 'undefined') return;
    try { Object.defineProperty(window, n, {value: {}, writable: true, configurable: true}); } catch(e) {}
  }
  for (var i = 0; i < data.winFns.length; i++) addFn(data.winFns[i]);
  for (var j = 0; j < data.classes.length; j++) addFn(data.classes[j]);
  for (var k = 0; k < data.winObjs.length; k++) addObj(data.winObjs[k]);

  try {
    var n = navigator;
    var defs = data.navdefs;
    var keys = Object.keys(defs);
    for (var ki = 0; ki < keys.length; ki++) {
      var kn = keys[ki];
      if (kn in n) continue;
      var kt = defs[kn];
      var kv;
      if (kt === 'function') {
        try { kv = wrap(function(){ return null; }, kn); } catch(e) { kv = function(){ return null; }; }
      } else if (kt === 'object') {
        kv = {};
      } else if (kt === 'number') {
        kv = 0;
      } else if (kt === 'boolean') {
        kv = false;
      } else {
        kv = '';
      }
      try { Object.defineProperty(n, kn, {value: kv, writable: true, configurable: true}); } catch(e) {}
    }
  } catch(e) {}

  // CSSStyleDeclaration / getComputedStyle
  (function(){
    var nums = data.cssNums;
    var camelNames = data.cssNames;
    var vals = data.cssVals;
    var supported = {};
    for (var si = 0; si < data.cssSupported.length; si++) supported[data.cssSupported[si]] = true;
    function CSSStyleDeclaration(){}
    var NativeCSSStyleDeclaration = wrap(CSSStyleDeclaration, 'CSSStyleDeclaration');
    var proto = {};
    Object.defineProperties(proto, {
      cssText: {get: wrap(function(){ return ''; }, 'get cssText'), set: wrap(function(v){}, 'set cssText'), enumerable: true, configurable: true},
      length: {get: wrap(function(){ return nums.length; }, 'get length'), enumerable: true, configurable: true},
      parentRule: {get: wrap(function(){ return null; }, 'get parentRule'), enumerable: true, configurable: true},
      cssFloat: {get: wrap(function(){ return this.getPropertyValue('float'); }, 'get cssFloat'), set: wrap(function(v){}, 'set cssFloat'), enumerable: true, configurable: true},
      constructor: {value: NativeCSSStyleDeclaration, enumerable: false, configurable: true, writable: true}
    });
    proto.getPropertyPriority = wrap(function(p){ return ''; }, 'getPropertyPriority');
    proto.getPropertyValue = wrap(function(p){
      var s = String(p);
      if (Object.prototype.hasOwnProperty.call(this, s)) return String(this[s]);
      var cam = s.replace(/-([a-z])/g, function(m,c){ return c.toUpperCase(); });
      if (cam.indexOf('webkit') === 0) cam = 'webkit' + cam.slice(6);
      if (s === 'float') cam = 'cssFloat';
      if (Object.prototype.hasOwnProperty.call(this, cam)) return String(this[cam]);
      return '';
    }, 'getPropertyValue');
    proto.item = wrap(function(i){ var v = this[String(i)]; return v === undefined ? '' : String(v); }, 'item');
    proto.removeProperty = wrap(function(p){ return ''; }, 'removeProperty');
    proto.setProperty = wrap(function(p, v, pr){}, 'setProperty');
    try { Object.defineProperty(proto, Symbol.toStringTag, {value: 'CSSStyleDeclaration', configurable: true}); } catch(e) {}
    Object.defineProperty(proto, 'constructor', {value: NativeCSSStyleDeclaration, enumerable: false, configurable: true, writable: true});

    function makeTarget(){
      var t = Object.create(proto);
      for (var i = 0; i < nums.length; i++) {
        Object.defineProperty(t, String(i), {value: nums[i], writable: false, enumerable: true, configurable: true});
      }
      for (var j = 0; j < camelNames.length; j++) {
        var n = camelNames[j];
        Object.defineProperty(t, n, {value: (n in vals) ? vals[n] : '', writable: true, enumerable: n.indexOf('epub') !== 0, configurable: true});
      }
      return t;
    }
    function kebabToCamel(s){
      var cam = s.replace(/-([a-z])/g, function(m,c){ return c.toUpperCase(); });
      if (cam.indexOf('webkit') === 0) cam = 'webkit' + cam.slice(6);
      if (s === 'float') cam = 'cssFloat';
      return cam;
    }
    var __gcsImpl = function(el){
      var target = makeTarget();
      var proxy = new Proxy(target, {
        get: function(t,k,r){
          if (typeof k !== 'string') return Reflect.get(t, k, t);
          var v;
          if (Object.prototype.hasOwnProperty.call(t, k)) v = t[k];
          else if (k in t) v = Reflect.get(t, k, t);
          else {
            var cam = kebabToCamel(k);
            if (Object.prototype.hasOwnProperty.call(t, cam)) v = t[cam];
            else if (supported[k]) v = '';
            else v = undefined;
          }
          return v;
        },
        has: function(t,k){
          var h;
          if (typeof k === 'string') h = Object.prototype.hasOwnProperty.call(t,k) || (k in t) || supported[k] === true;
          else h = Reflect.has(t,k);
          return h;
        },
        ownKeys: function(t){ return Reflect.ownKeys(t); },
        getOwnPropertyDescriptor: function(t,k){
          var d = Reflect.getOwnPropertyDescriptor(t,k);
          if (!d && typeof k === 'string' && supported[k]) d = {value: '', writable: true, enumerable: true, configurable: true};
          return d;
        },
        getPrototypeOf: function(t){ return proto; }
      });
      return proxy;
    };
    window.getComputedStyle = wrap(__gcsImpl, 'getComputedStyle');
  })();

  // HTMLIFrameElement.contentWindow
  __IFRAME_JS__
})();
"""
js = js.replace("__LENGJING_ENGINE_DATA__", json.dumps(data, ensure_ascii=False))
js = js.replace("__IFRAME_JS__", iframe_js)
inc = '// Generated by lengjing-engine/tools/gen_compat_shims.py.\nstatic const char kCompatBootstrap[] = R"LJJS(' + js + ')LJJS";\n'
(ROOT / "src" / "env" / "compat_shims.inc").write_text(inc, encoding="utf-8")
print("wrote inc bytes", len(inc), "data", len(json.dumps(data)), "navdefs", len(navdefs), "classes", len(missing), "fns", len(win_fns))
