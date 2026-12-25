(function(){
  var IF = window.HTMLIFrameElement && HTMLIFrameElement.prototype;
  if (!IF) return;
  var desc = Object.getOwnPropertyDescriptor(IF, 'contentWindow');
  if (!desc || !desc.get) return;
  var wrap = __lengjing__.wrapNative;
  var seen = new WeakSet();
  function makeCtor(name){
    var f = wrap(function(){}, name);
    try { Object.defineProperty(f, 'constructor', {value: f, writable: true, configurable: true, enumerable: false}); } catch(e) {}
    try { if (f.prototype) f.prototype.constructor = f; } catch(e) {}
    return f;
  }
  var newGetter = wrap(function(){
    var w = desc.get.call(this);
    if (!w) return w;
    if (!this.parentNode) return null;
    try {
      if (!seen.has(w)) {
        seen.add(w);
        var proto = Object.getPrototypeOf(w);
        var fnProto = wrap(function(){}, '');
        var ParentFunction = Function;
        var fn = wrap(function(){
          var created = ParentFunction.apply(null, arguments);
          try { Object.setPrototypeOf(created, fnProto); } catch(e) {}
          return created;
        }, 'Function');
        try { Object.defineProperty(fnProto, 'constructor', {value: fn, writable: true, configurable: true, enumerable: false}); } catch(e) {}
        try { Object.setPrototypeOf(fn, fnProto); } catch(e) {}
        try { Object.defineProperty(fn, 'prototype', {value: fnProto, writable: false, enumerable: false, configurable: false}); } catch(e) {}
        try { Object.defineProperty(fn, 'length', {value: 1, writable: false, enumerable: false, configurable: true}); } catch(e) {}
        var Win = wrap(function(){}, 'Window');
        var p = Object.create(proto);
        Object.defineProperty(p, 'constructor', {value: Win, writable: true, configurable: true, enumerable: false});
        try { Object.defineProperty(p, Symbol.toStringTag, {value: 'Window', configurable: true}); } catch(e) {}
        try { Object.setPrototypeOf(Win, fnProto); } catch(e) {}
        try { Object.defineProperty(Win, 'prototype', {value: p, writable: false, enumerable: false, configurable: false}); } catch(e) {}
        try { Object.setPrototypeOf(w, p); } catch(e) {}
        Object.defineProperty(w, 'Function', {value: fn, writable: true, enumerable: false, configurable: true});
        Object.defineProperty(w, 'Window', {value: Win, writable: true, enumerable: false, configurable: true});
        Object.defineProperty(w, 'Object', {value: makeCtor('Object'), writable: true, enumerable: false, configurable: true});
      }
    } catch(e) {}
    return w;
  }, 'get contentWindow');
  try { Object.defineProperty(IF, 'contentWindow', {get: newGetter, set: desc.set, enumerable: desc.enumerable, configurable: desc.configurable}); } catch(e) {}
})();
