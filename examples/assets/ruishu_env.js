'use strict';
/**
 * env_form.js —— 瑞数「形态正确」完整桩（形态优先于字段多少）
 *
 * 与同目录 env.js（高保真桩，逐属性对齐真实 Chromium 描述符表）并列存在，两者是**两种对象模型形态**：
 *   - env.js      ：window 为独立对象、标准全局作为 window 自有属性；逐属性描述符对齐（适合 P004 类目标）
 *   - env_form.js ：window 由 Window.prototype 实例化，原型链 Window → EventTarget → globalThis；
 *                   navigator/document 用**data 属性普通对象**；Node≥21 只读全局用 defineProperty 覆盖
 *
 * 何时用本文件：高保真桩产出的 token 长度落在「短档/降级档」、重放得 200 空 body 或 412（同挑战浏览器可过）时，
 * 说明 VM 因对象/原型/描述符形态差异走了另一条分支——换本桩即可（实测：维普类目标由短 token → 正确档并通过）。
 * 判据不是「字段多寡/是否精简」，而是「能否产出被服务端接受的 token」——先查挑战 URL/协议，再查形态，最后查行为节奏。
 *
 * 契约：setup(P) -> { window, document, jar(), jarRaw, tsSnapshot(), telemetry, logs }
 *   P: { url, ua, meta_id?, meta_content?, profile?, realTimers? }
 *   本模块只搭环境，不执行目标代码（ts_code / js_code 由 cookie_t.js 按顺序 runInThisContext）。
 */
function setup(P) {
  P = P || {};
  const pageUrl = String(P.url || 'https://example.com/');
  const u = new URL(pageUrl);
  const ORIGIN = u.origin, HOST = u.host, HOSTNAME = u.hostname, PATH = u.pathname, SEARCH = u.search || '', HREF = u.href;
  const UA = String(P.ua || 'Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/143.0.0.0 Safari/537.36');
  const uaMajor = (UA.match(/Chrome\/(\d+)/) || [])[1] || '143';
  const metaContent = String(P.meta_content || '');
  const realTimers = P.realTimers !== false;

  const telemetry = [];
  const logs = [];
  const jarMap = new Map();
  const jarRaw = [];

  // ---------- 原生身份伪装 ----------
  function _native(name) {
    var f = function () {};
    f.prototype.toString = function () { return 'function ' + name + '() { [native code] }'; };
    try { Object.defineProperty(f, 'name', { value: name, configurable: true }); } catch (e) {}
    return f;
  }
  // 定义自有属性；window 的原型链直通 globalThis，而 Node≥21 的 navigator/performance/crypto
  // 是只读 getter——严格模式下直接赋值会抛错，必须 defineProperty 建自有属性（形态正确桩的关键一环）。
  function def(o, k, v) { Object.defineProperty(o, k, { value: v, configurable: true, writable: true, enumerable: true }); return v; }

  // ---------- 原型链：Window → EventTarget → globalThis ----------
  const EventTarget = _native('EventTarget');
  Object.setPrototypeOf(EventTarget.prototype, globalThis);
  const Node = _native('Node');
  Object.setPrototypeOf(Node.prototype, EventTarget.prototype);
  const Element = _native('Element');
  Object.setPrototypeOf(Element.prototype, Node.prototype);
  const HTMLElement = _native('HTMLElement');
  Object.setPrototypeOf(HTMLElement.prototype, Element.prototype);
  const Window = _native('Window');
  Object.setPrototypeOf(Window.prototype, EventTarget.prototype);

  const window = Object.create(Window.prototype);
  window.constructor = Window;
  window.toString = function toString() { return '[object Window]'; };
  window.window = window.self = window.top = window.parent = window;
  window.attachEvent = function () {};
  // 定时器：默认空实现让同步执行后干净收尾（实测真定时器/空函数对标准版接受性影响一致）
  window.setInterval = function () { return 0; };
  window.setTimeout = function (fn) { return realTimers ? setTimeout(fn, 0) : 0; };
  window.clearInterval = function () {};
  window.clearTimeout = function () {};
  window.requestAnimationFrame = function () { return 0; };
  window.cancelAnimationFrame = function () {};
  window.ActiveXObject = undefined;

  // ---------- 元素构造器族 ----------
  function _el(name, tag) {
    const C = _native(name);
    C.prototype.tagName = tag;
    Object.setPrototypeOf(C.prototype, HTMLElement.prototype);
    return C;
  }
  const HTMLDivElement = _el('HTMLDivElement', 'DIV');
  const HTMLBaseElement = _el('HTMLBaseElement', 'BASE');
  const HTMLScriptElement = _el('HTMLScriptElement', 'SCRIPT');
  const HTMLAnchorElement = _el('HTMLAnchorElement', 'A');
  const HTMLIFrameElement = _el('HTMLIFrameElement', 'IFRAME');
  const HTMLImageElement = _el('HTMLImageElement', 'IMG');
  const HTMLFormElement = _el('HTMLFormElement', 'FORM');
  const HTMLInputElement = _el('HTMLInputElement', 'INPUT');
  const HTMLCanvasElement = _el('HTMLCanvasElement', 'CANVAS');
  const HTMLMetaElement = _el('HTMLMetaElement', 'META');
  const HTMLBodyElement = _el('HTMLBodyElement', 'BODY');
  const HTMLHtmlElement = _el('HTMLHtmlElement', 'HTML');
  const HTMLHeadElement = _el('HTMLHeadElement', 'HEAD');

  const CanvasRenderingContext2D = _native('CanvasRenderingContext2D');
  Object.setPrototypeOf(CanvasRenderingContext2D.prototype, EventTarget.prototype);
  (function (P2) {
    for (const m of ['fillText', 'fillRect', 'clearRect', 'beginPath', 'moveTo', 'lineTo', 'arc', 'fill', 'stroke', 'save', 'restore', 'translate', 'scale', 'rotate', 'drawImage']) P2[m] = function () {};
    P2.fillStyle = '#000'; P2.strokeStyle = '#000'; P2.font = '10px sans-serif'; P2.textBaseline = 'alphabetic';
    P2.measureText = function (t) { return { width: String(t == null ? '' : t).length * 7.2 }; };
    P2.getImageData = function (x, y, w, h) { w = w | 0; h = h | 0; return { data: new Uint8ClampedArray(Math.max(0, w * h * 4)), width: w, height: h }; };
    P2.createImageData = function (w, h) { w = w | 0; h = h | 0; return { data: new Uint8ClampedArray(Math.max(0, w * h * 4)), width: w, height: h }; };
    P2.createLinearGradient = function () { return {}; };
    P2.createRadialGradient = function () { return {}; };
    P2.createPattern = function () { return {}; };
  })(CanvasRenderingContext2D.prototype);

  // ---------- 元素实例 ----------
  const div = Object.create(HTMLDivElement.prototype);
  div.getElementsByTagName = function () { return []; };
  div.appendChild = function (n) { return n; };
  div.getBoundingClientRect = function () { return { x: 0, y: 0, top: 0, left: 0, bottom: 0, right: 0, width: 0, height: 0 }; };

  const base = Object.create(HTMLBaseElement.prototype);
  base.href = ORIGIN + '/'; base.length = 0;

  const script = Object.create(HTMLScriptElement.prototype);
  script.getAttribute = function (a) { return a === 'r' ? 'm' : (a === 'type' ? 'text/javascript' : (a === 'src' ? '' : null)); };
  script.innerText = '';
  script.parentElement = { removeChild: function () {} };
  script.parentNode = { removeChild: function () {} };
  try { Object.defineProperty(script, 'src', { get: function () { return String(P.ext_src || ''); }, configurable: true }); } catch (e) {}

  function makeAnchor(href) {
    const a = Object.create(HTMLAnchorElement.prototype);
    let an = '';
    const apply = function (v) {
      an = String(v || '');
      try {
        const uu = new URL(an, HREF);
        a.protocol = uu.protocol; a.host = uu.host; a.hostname = uu.hostname; a.port = uu.port;
        a.pathname = uu.pathname; a.search = uu.search; a.hash = uu.hash; a.origin = uu.origin; a.href_ = uu.href;
      } catch (e) {}
    };
    Object.defineProperty(a, 'href', { get: function () { return a.href_ !== undefined ? a.href_ : an; }, set: apply, configurable: true });
    apply(href || HREF);
    return a;
  }
  const a = makeAnchor(HREF);

  const iframe = Object.create(HTMLIFrameElement.prototype);
  iframe.contentWindow = window;
  const img = Object.create(HTMLImageElement.prototype);
  const form = Object.create(HTMLFormElement.prototype);
  form.elements = { length: 0, item: function () { return null; } };
  form.length = 0; form.method = 'get'; form.enctype = 'application/x-www-form-urlencoded'; form.encoding = 'application/x-www-form-urlencoded';
  form.action = HREF; form.acceptCharset = ''; form.target = ''; form.name = ''; form.noValidate = false;
  form.appendChild = function (n) { return n; }; form.submit = function () {}; form.reset = function () {};
  const input = Object.create(HTMLInputElement.prototype);
  const canvas = Object.create(HTMLCanvasElement.prototype);
  canvas.width = 300; canvas.height = 150;
  canvas.getContext = function (t) { return (t === '2d' || t === 'webgl' || t === 'webgl2') ? new CanvasRenderingContext2D() : null; };
  canvas.toDataURL = function () { return 'data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAAMgAAAAoCAYAAAC7HLUcAAAEDklEQVR4Ae'; };

  const meta = Object.create(HTMLMetaElement.prototype);
  meta.getAttribute = function (x) { return x === 'r' ? 'm' : (x === 'content' ? metaContent : null); };
  meta.content = metaContent;
  meta.parentNode = { removeChild: function () {} };

  const body = Object.create(HTMLBodyElement.prototype);
  body.getElementsByTagName = function () { return []; };
  body.appendChild = function (n) { return n; };
  body.clientWidth = 1920; body.clientHeight = 937; body.offsetWidth = 1920; body.offsetHeight = 937;
  body.getBoundingClientRect = function () { return { x: 0, y: 0, top: 0, left: 0, bottom: 937, right: 1920, width: 1920, height: 937 }; };

  const documentElement = Object.create(HTMLHtmlElement.prototype);
  documentElement.getElementsByTagName = function (t) { return t === 'head' ? [head] : (t === 'body' ? [body] : []); };
  documentElement.clientWidth = 1920; documentElement.clientHeight = 937; documentElement.offsetWidth = 1920; documentElement.offsetHeight = 937;
  documentElement.getBoundingClientRect = body.getBoundingClientRect;

  const head = Object.create(HTMLHeadElement.prototype);
  head.appendChild = function (n) { return n; };
  head.getElementsByTagName = function () { return []; };

  // ---------- Document（data 属性普通对象）----------
  const Document = _native('Document');
  Document.prototype.getElementsByTagName = function (t) {
    if (t === 'base') return base;
    if (t === 'script') return [script, script, script];
    if (t === 'meta') return [meta, meta];
    if (t === 'head') return [head];
    if (t === 'body') return [body];
    if (t === 'html') return [documentElement];
    return [];
  };
  Document.prototype.createElement = function (t) {
    if (t === 'div') return div;
    if (t === 'form') return form;
    if (t === 'a') return makeAnchor(HREF);
    if (t === 'input') return input;
    if (t === 'canvas') return canvas;
    if (t === 'iframe') return iframe;
    if (t === 'img') return img;
    if (t === 'script') return script;
    if (t === 'meta') return meta;
    return Object.create(HTMLDivElement.prototype);
  };
  Document.prototype.getElementById = function (id) { return id === 'body' ? body : (id === 'all' ? undefined : (String(id) === 'm' ? meta : meta)); };
  Document.prototype.getElementsByClassName = function () { return []; };
  Document.prototype.getElementsByName = function () { return []; };
  Document.prototype.querySelector = function () { return null; };
  Document.prototype.querySelectorAll = function () { return []; };
  Document.prototype.appendChild = function (n) { return n; };
  Document.prototype.removeChild = function (n) { return n; };
  Document.prototype.addEventListener = function () {};
  Document.prototype.removeEventListener = function () {};
  Document.prototype.hasFocus = function () { return false; };
  Object.setPrototypeOf(Document.prototype, Node.prototype);

  const HTMLDocument = _native('HTMLDocument');
  HTMLDocument.prototype.visibilityState = 'visible';
  HTMLDocument.prototype.hidden = false;
  HTMLDocument.prototype.characterSet = 'UTF-8';
  HTMLDocument.prototype.charset = 'UTF-8';
  HTMLDocument.prototype.inputEncoding = 'UTF-8';
  HTMLDocument.prototype.contentType = 'text/html';
  HTMLDocument.prototype.compatMode = 'CSS1Compat';
  HTMLDocument.prototype.readyState = 'loading';
  HTMLDocument.prototype.referrer = '';
  HTMLDocument.prototype.title = '';
  HTMLDocument.prototype.URL = HREF;
  HTMLDocument.prototype.documentURI = HREF;
  HTMLDocument.prototype.baseURI = HREF;
  HTMLDocument.prototype.domain = HOSTNAME;
  HTMLDocument.prototype.body = body;
  HTMLDocument.prototype.documentElement = documentElement;
  HTMLDocument.prototype.head = head;
  // cookie：真实浏览器为原型访问器，getter 返回全部 Cookie 串（"k=v; k2=v2"）；这里累积 jar（enable_ 与 T 都保留）
  Object.defineProperty(HTMLDocument.prototype, 'cookie', {
    configurable: true, enumerable: true,
    get: function () { return Array.from(jarMap, function (e) { return e[0] + '=' + e[1]; }).join('; '); },
    set: function (v) {
      const raw = String(v); jarRaw.push(raw);
      const first = raw.split(';')[0];
      const i = first.indexOf('=');
      if (i > 0) jarMap.set(first.slice(0, i).trim(), first.slice(i + 1).trim());
    },
  });
  Object.setPrototypeOf(HTMLDocument.prototype, Document.prototype);

  const document = Object.create(HTMLDocument.prototype);
  Object.defineProperty(document, 'location', { get: function () { return window.location; }, configurable: true });
  Object.defineProperty(document, 'all', { get: function () { return undefined; }, configurable: true });
  window.document = document;

  // ---------- history / screen / location ----------
  const history = { length: 2, state: null, scrollRestoration: 'auto', pushState: function () {}, replaceState: function () {}, back: function () {}, forward: function () {}, go: function () {} };
  window.history = history;
  const screen = { width: 1920, height: 1080, availWidth: 1920, availHeight: 1032, colorDepth: 24, pixelDepth: 24, availLeft: 0, availTop: 0, orientation: { type: 'landscape-primary', angle: 0 } };
  window.screen = screen;
  const location = {
    ancestorOrigins: {}, href: HREF, origin: ORIGIN, protocol: u.protocol, host: HOST, hostname: HOSTNAME,
    port: u.port, pathname: PATH, search: SEARCH, hash: u.hash || '',
    assign: function () {}, replace: function () {}, reload: function () {}, toString: function () { return HREF; },
  };
  window.location = location;

  // ---------- navigator（完整字段，data 属性普通对象）----------
  const pluginObj = { length: 0, item: function () { return null; }, namedItem: function () { return null; }, refresh: function () {} };
  for (let i = 0; i < 5; i++) pluginObj[i] = { name: '', filename: '', description: '', length: 0 };
  const mimeObj = { length: 0, item: function () { return null; }, namedItem: function () { return null; } };
  for (let j = 0; j < 2; j++) mimeObj[j] = { type: '', suffixes: '', description: '' };
  const NAV = {
    appCodeName: 'Mozilla', appName: 'Netscape',
    appVersion: UA.replace(/^Mozilla\//, ''),
    userAgent: UA, platform: 'Win32', vendor: 'Google Inc.', vendorSub: '',
    product: 'Gecko', productSub: '20030107',
    language: 'zh-CN', languages: ['zh-CN', 'zh'], onLine: true, cookieEnabled: true, doNotTrack: null,
    hardwareConcurrency: 16, deviceMemory: 8, maxTouchPoints: 0, webdriver: false, pdfViewerEnabled: true,
    plugins: pluginObj, mimeTypes: mimeObj,
    connection: { effectiveType: '4g', rtt: 50, downlink: 10, saveData: false, onchange: null, addEventListener: function () {}, removeEventListener: function () {} },
    userAgentData: { brands: [{ brand: 'Google Chrome', version: uaMajor }, { brand: 'Chromium', version: uaMajor }], mobile: false, platform: 'Windows', getHighEntropyValues: function () { return Promise.resolve({}); }, toJSON: function () { return { brands: this.brands, mobile: this.mobile, platform: this.platform }; } },
    geolocation: { getCurrentPosition: function () {}, watchPosition: function () {} },
    permissions: { query: function () { return Promise.resolve({ state: 'prompt' }); } },
  };
  def(window, 'navigator', NAV);
  def(window, 'clientInformation', NAV);

  // ---------- storage / performance / crypto ----------
  function _mkStorage() { const m = {}; return { get length() { return Object.keys(m).length; }, key: function (i) { return Object.keys(m)[i] || null; }, getItem: function (k) { return k in m ? m[k] : null; }, setItem: function (k, v) { m[k] = String(v); }, removeItem: function (k) { delete m[k]; }, clear: function () { m = {}; } }; }
  def(window, 'localStorage', _mkStorage());
  def(window, 'sessionStorage', _mkStorage());
  def(window, 'indexedDB', { open: function () { return { onsuccess: null, onerror: null, onupgradeneeded: null, result: {} }; }, deleteDatabase: function () { return {}; }, cmp: function () { return 0; }, databases: function () { return Promise.resolve([]); } });

  const _t0 = Date.now();
  const PERFORMANCE = {
    now: function () { return Date.now() - _t0; }, timeOrigin: _t0,
    timing: { navigationStart: _t0, fetchStart: _t0, domainLookupStart: _t0, domainLookupEnd: _t0, connectStart: _t0, connectEnd: _t0, requestStart: _t0, responseStart: _t0, responseEnd: _t0, domContentLoadedEventEnd: _t0, loadEventEnd: _t0 },
    navigation: { type: 0, redirectCount: 0 },
    getEntries: function () { return []; }, getEntriesByType: function () { return []; }, getEntriesByName: function () { return []; },
    mark: function () {}, measure: function () {}, clearMarks: function () {}, clearMeasures: function () {},
  };
  def(window, 'performance', PERFORMANCE);
  const CRYPTO = { getRandomValues: function (arr) { for (let i = 0; i < arr.length; i++) arr[i] = Math.floor(Math.random() * 256); return arr; }, randomUUID: function () { return '00000000-0000-4000-8000-000000000000'; } };
  def(window, 'crypto', CRYPTO);

  // ---------- 受控出口（吞掉型空实现 + 遥测记录；零外联）----------
  const XMLHttpRequest = _native('XMLHttpRequest');
  XMLHttpRequest.prototype.open = function (method, url) { this.responseURL = String(url); return url; };
  XMLHttpRequest.prototype.setRequestHeader = function () {};
  XMLHttpRequest.prototype.send = function () { telemetry.push({ ch: 'xhr', url: String(this.responseURL || '').slice(0, 300) }); };
  XMLHttpRequest.prototype.abort = function () {};
  XMLHttpRequest.prototype.getResponseHeader = function () { return null; };
  XMLHttpRequest.prototype.getAllResponseHeaders = function () { return ''; };
  window.XMLHttpRequest = XMLHttpRequest;
  window.fetch = function (input) { telemetry.push({ ch: 'fetch', url: String((input && input.url) || input).slice(0, 300) }); return Promise.resolve({ ok: true, status: 200, headers: { get: function () { return null; } }, text: function () { return Promise.resolve(''); }, json: function () { return Promise.resolve({}); } }); };
  window.WebSocket = _native('WebSocket');
  window.WebSocket.prototype.send = function () {};
  window.WebSocket.prototype.close = function () {};
  window.sendBeacon = function (url) { telemetry.push({ ch: 'sendBeacon', url: String(url).slice(0, 300) }); return true; };
  if (window.navigator) window.navigator.sendBeacon = window.sendBeacon;

  // ---------- 全局别名（window.X 与裸全局 X 同源）----------
  for (const k in window) { try { if (!(k in globalThis) && k !== 'window') globalThis[k] = window[k]; } catch (e) {} }
  globalThis.window = window;
  globalThis.self = window;
  globalThis.top = window;
  globalThis.parent = window;
  globalThis.document = document;
  globalThis.screen = screen;
  globalThis.location = location;
  globalThis.history = history;
  globalThis.EventTarget = EventTarget;
  globalThis.Node = Node;
  globalThis.Element = Element;
  globalThis.HTMLElement = HTMLElement;
  globalThis.Window = Window;
  globalThis.Document = Document;
  globalThis.HTMLDocument = HTMLDocument;
  globalThis.HTMLCanvasElement = HTMLCanvasElement;
  globalThis.HTMLAnchorElement = HTMLAnchorElement;
  globalThis.HTMLFormElement = HTMLFormElement;
  globalThis.HTMLMetaElement = HTMLMetaElement;
  globalThis.CanvasRenderingContext2D = CanvasRenderingContext2D;
  globalThis.XMLHttpRequest = XMLHttpRequest;
  // Node ≥21 的 navigator / performance / crypto 为只读 getter —— 必须 defineProperty 覆盖
  for (const [k, v] of [['navigator', NAV], ['performance', PERFORMANCE], ['crypto', CRYPTO]]) {
    try { Object.defineProperty(globalThis, k, { value: v, configurable: true, writable: true }); } catch (e) {}
  }
  globalThis.clientInformation = NAV;
  globalThis.isSecureContext = true;
  globalThis.innerWidth = 1920; globalThis.innerHeight = 937;
  globalThis.outerWidth = 1920; globalThis.outerHeight = 1080;
  globalThis.devicePixelRatio = 1; globalThis.pageXOffset = 0; globalThis.pageYOffset = 0;
  globalThis.scrollX = 0; globalThis.scrollY = 0; globalThis.name = ''; globalThis.closed = false;
  globalThis.matchMedia = function (q) { return { matches: false, media: String(q), onchange: null, addListener: function () {}, removeListener: function () {}, addEventListener: function () {}, removeEventListener: function () {}, dispatchEvent: function () { return true; } }; };
  globalThis.getComputedStyle = function () { return { getPropertyValue: function () { return ''; } }; };
  globalThis.btoa = function (s) { return Buffer.from(String(s), 'binary').toString('base64'); };
  globalThis.atob = function (s) { return Buffer.from(String(s), 'base64').toString('binary'); };
  if (realTimers) { globalThis.setTimeout = setTimeout; globalThis.clearTimeout = clearTimeout; globalThis.setInterval = setInterval; globalThis.clearInterval = clearInterval; globalThis.queueMicrotask = queueMicrotask; }
  globalThis.requestAnimationFrame = function () { return 0; };
  globalThis.cancelAnimationFrame = function () {};
  globalThis.addEventListener = function () {};
  globalThis.removeEventListener = function () {};
  // 常见事件构造器（行为/生命周期派发用；存在性探测）
  for (const nm of ['Event', 'CustomEvent', 'MouseEvent', 'KeyboardEvent', 'PointerEvent', 'UIEvent', 'TouchEvent', 'FocusEvent', 'ProgressEvent', 'ErrorEvent', 'MessageEvent']) {
    if (!(nm in globalThis)) globalThis[nm] = class { constructor(type, init) { this.type = type; Object.assign(this, init || {}); } preventDefault() {} stopPropagation() {} };
  }
  // WAF/瑞数 CSP 内联探测函数（无 CSP 环境必然可调用）
  globalThis.aliyun_csp_inline_test_func = function () {};
  globalThis.console = globalThis.console || {};

  // ---------- 句柄 ----------
  return {
    window, document,
    jar: function () { return Array.from(jarMap, function (e) { return e[0] + '=' + e[1]; }); },
    jarRaw,
    tsSnapshot: function () { try { return globalThis.$_ts ? JSON.parse(JSON.stringify(globalThis.$_ts, function (k, v) { return typeof v === 'function' ? '[fn]' : v; })) : null; } catch (e) { return null; } },
    telemetry, logs,
  };
}

module.exports = { setup };
