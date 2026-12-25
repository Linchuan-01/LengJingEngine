// Standalone shape probe. Runs in both lengjing_engine and a real Chrome page.
// Returns a JSON string so the result can be diffed across runtimes.
(function () {
  function desc(obj, name) {
    var d = Object.getOwnPropertyDescriptor(obj, name);
    if (!d) return null;
    var out = {
      enumerable: d.enumerable,
      configurable: d.configurable,
      hasGet: typeof d.get === "function",
      hasSet: typeof d.set === "function",
    };
    if (Object.prototype.hasOwnProperty.call(d, "writable")) {
      out.writable = d.writable;
    }
    if (Object.prototype.hasOwnProperty.call(d, "value")) {
      out.valueType = typeof d.value;
    }
    return out;
  }

  var navProto = Object.getPrototypeOf(navigator);
  var winProto = Object.getPrototypeOf(window);
  var screenProto = Object.getPrototypeOf(screen);
  var docProto = Object.getPrototypeOf(document);

  return JSON.stringify({
    navigator: {
      ctor: navProto.constructor ? navProto.constructor.name : null,
      tag: Object.prototype.toString.call(navigator),
      ownUA: Object.prototype.hasOwnProperty.call(navigator, "userAgent"),
      userAgent: desc(navProto, "userAgent"),
      languages: desc(navProto, "languages"),
      keys: Object.keys(navProto),
    },
    window: {
      tag: Object.prototype.toString.call(window),
      innerWidth: desc(window, "innerWidth") || desc(winProto, "innerWidth"),
      devicePixelRatio:
        desc(window, "devicePixelRatio") ||
        desc(winProto, "devicePixelRatio"),
    },
    screen: {
      tag: Object.prototype.toString.call(screen),
      width: desc(screenProto, "width"),
    },
    location: {
      tag: Object.prototype.toString.call(location),
      href: location.href,
    },
    document: {
      tag: Object.prototype.toString.call(document),
      cookie: desc(docProto, "cookie"),
      URL: desc(docProto, "URL"),
    },
    toStrings: {
      setTimeout: Function.prototype.toString.call(setTimeout),
      navUA: Function.prototype.toString.call(
        Object.getOwnPropertyDescriptor(navProto, "userAgent").get
      ),
      createElement: Function.prototype.toString.call(document.createElement),
    },
    time: {
      tz: Intl.DateTimeFormat().resolvedOptions().timeZone,
      offset: new Date().getTimezoneOffset(),
    },
  });
})();
