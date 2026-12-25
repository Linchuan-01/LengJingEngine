# JavaScript API

> [文档首页](index.md) › JavaScript API

本文档介绍页面上下文中可用的浏览器全局环境，以及 lengjing-engine 注入的 `__lengjing__` 工具对象。

默认工具命名空间为 `__lengjing__`，可在创建 Runtime 时修改：

```python
runtime = LengJingEngine.Runtime(tool_namespace="__my_env__")
```

此时所有工具调用都使用 `__my_env__` 代替下面的 `__lengjing__`。

---

## 1. 页面全局环境

每个 Context 都会安装接近 Chromium 的浏览器全局对象：

- `window` / `self` / `globalThis`
- `document`
- `navigator`
- `location`
- `history`
- `screen`
- `localStorage` / `sessionStorage`
- `performance`
- `crypto` / `Crypto` / `SubtleCrypto`
- `XMLHttpRequest` / `fetch`
- `URL` / `URLSearchParams`
- `Headers` / `Request` / `Response`
- `AbortController` / `AbortSignal`
- `Blob` / `File`
- `TextEncoder` / `TextDecoder`
- `atob` / `btoa`
- `Event` / `EventTarget` / `CustomEvent` / `MouseEvent` / `PointerEvent` / `MessageEvent`
- `setTimeout` / `clearTimeout` / `setInterval` / `clearInterval` / `requestAnimationFrame`
- `MessageChannel` / `MessagePort`
- `IndexedDB`（纯内存实现）
- `CanvasRenderingContext2D` / `OffscreenCanvas`
- `WebGLRenderingContext` / `WebGL2RenderingContext`
- `AudioContext` / `OfflineAudioContext`
- `chrome.loadTimes()` / `chrome.csi()` / `chrome.app`
- `navigator.plugins` / `navigator.mimeTypes` / `navigator.userAgentData`

> 本运行时不是完整 Chromium，具体边界见 [环境与指纹](environment.md) 和 [路线图](roadmap.md)。

---

## 2. 工具对象 `__lengjing__`

### `__lengjing__.data`

由 Python `ctx.expose()` 注入的数据和函数：

```python
ctx.expose(42, "answer")
ctx.expose({"html": "<html></html>"}, "snapshot")
ctx.expose(lambda msg: print("JS:", msg), "log")
```

```js
__lengjing__.data.answer;        // 42
__lengjing__.data.snapshot.html; // "<html></html>"
__lengjing__.data.log("hello");
```

Python 可调用对象会被转换为 JS 函数；JS 调用会重新进入 Python，并自动处理 GIL 转换。

### `__lengjing__.netLog`

网络请求记录器：

```js
__lengjing__.netLog.entries; // 数组
```

每条记录通常包含：

| 字段 | 类型 | 说明 |
|---|---|---|
| `method` | `string` | HTTP 方法，如 `GET` / `POST` |
| `url` | `string` | 请求 URL（已解析为绝对地址） |
| `headers` | `object` | 请求头 |
| `cookieHeader` | `string` | 发出时附加的 Cookie 头 |
| `body` | `string` | 请求体 |
| `async` | `boolean` | 是否异步 XHR |
| `time` | `number` | 事件循环时间 |

在 `real_network=False` 模式下，XHR/fetch 只记录请求并返回空响应；在 `real_network=True` 模式下，请求会真实发送，同时仍保留记录。

常见用法：

```js
__lengjing__.netLog.entries.length = 0;
var xhr = new XMLHttpRequest();
xhr.open("POST", "https://example.com/api");
xhr.setRequestHeader("Content-Type", "application/json");
xhr.send(JSON.stringify({a: 1}));
var entry = __lengjing__.netLog.entries[0];
```

### `__lengjing__.eventLoop`

用于 JS 侧驱动事件循环：

```js
__lengjing__.eventLoop.advance(50);
__lengjing__.eventLoop.sleep(100);
__lengjing__.eventLoop.tick(20);
__lengjing__.eventLoop.drain();
__lengjing__.eventLoop.drainMicrotasks();
__lengjing__.eventLoop.drainTimers();
```

- `sleep(ms)`：推进/等待指定时间后运行到期任务
- `advance(ms)` / `tick(ms)`：推进虚拟或系统时钟
- `drain()`：运行当前到期任务
- `drainMicrotasks()`：运行 Promise 微任务
- `drainTimers()`：运行到期定时器

Python 侧的 `ctx.advance(ms)`、`ctx.drain()` 与这些接口共用同一个事件循环。

### `__lengjing__.page`

| 方法 | 说明 |
|---|---|
| `page.load(snapshot)` | 从快照加载 HTML、资源并执行脚本 |
| `page.navigation()` | 返回 `{requested: boolean, url: string}` |
| `page.clearNavigation()` | 清除脚本触发的导航请求标记 |

`snapshot` 字段：

```js
__lengjing__.page.load({
  baseURL: "https://example.com/page",
  html: "<html><body>...</body></html>",
  headers: [["Content-Type", "text/html"]],
  resources: {
    "https://example.com/app.js": "window.loaded = true;",
    "/inline.js": "window.inline = 1;"
  }
});
```

说明：

- `html`：页面 HTML 字符串。
- `baseURL`：相对 URL 解析基准；缺省使用当前 `Context` URL。
- `headers`：页面响应头，数组 `[name, value]` 或键值对象。
- `resources`：资源映射；值可以是字符串或 `{body: "..."}`。
- 如果资源不在 `resources` 中且开启了 `real_network=True`，外链脚本会通过 `//net` 获取。
- `page.load` 成功返回 `true`，参数无效返回 `false`。

### `__lengjing__.input`

可信输入注入：

```js
__lengjing__.input.dispatchMouseEvent({
  type: "mousedown",
  target: document.body,
  clientX: 100,
  clientY: 200,
  button: 0,
  buttons: 1
});

__lengjing__.input.dispatchPointerEvent({
  type: "pointermove",
  target: document,
  clientX: 120,
  clientY: 205,
  button: 0,
  buttons: 1,
  pointerId: 1,
  pointerType: "mouse",
  isPrimary: true
});
```

- 支持 `dispatchMouseEvent(event)` / `dispatchPointerEvent(event)`。
- 事件触发时 `isTrusted` 为 `true`。
- 可用于验证码滑块、信任拖拽、指针事件采集等场景。
- `target` 可以是 DOM 节点、`document` 或 `window`。

### `__lengjing__.eventLoop` 其他方法

保留兼容接口（当前为空操作占位）：

```js
__lengjing__.eventLoop.setAutoAdvanceStep(10);
__lengjing__.eventLoop.setDateAdvanceStep(1);
__lengjing__.help();
```

### 其他工具方法

| 方法 | 说明 |
|---|---|
| `wrapNative(fn, name)` | 把 JS 函数包装成具有原生函数外观（名称、长度、原型行为）的函数/构造器 |
| `nativeMethod(fn, name)` | 创建原生外观的方法包装，用于补齐对象原型表面 |
| `cookieHeader()` | 返回当前页面 URL 对应的 Cookie 请求头 |
| `setCurrentScriptFor(source, name)` | 为动态执行脚本设置 `document.currentScript` 关联 |
| `applyWindowSurface(defs, strict)` | 按定义列表调整/清理 `window` 自有属性表面 |

`wrapNative` 示例：

```js
const fakeChannel = __lengjing__.wrapNative(function() {
  return { port1: {}, port2: {} };
}, "MessageChannel");
```

包装后的函数支持被 `new` 调用，保持 `name` 和 `length` 外观，并在调用时转发异常。

---

## 3. DOM 与事件

### DOM 能力

支持常见页面脚本需要的接口：

- `document.createElement` / `createTextNode` / `createComment` / `createDocumentFragment`
- `document.getElementById` / `getElementsByTagName` / `getElementsByClassName`
- `querySelector` / `querySelectorAll`
- `innerHTML` / `outerHTML` / `textContent` / `innerText`
- `appendChild` / `insertBefore` / `removeChild` / `cloneNode`
- `getAttribute` / `setAttribute` / `removeAttribute` / `hasAttribute`
- `classList`、`style`、`dataset`
- `children` / `childNodes` / `parentNode` / `firstChild` / `lastChild`
- `addEventListener` / `removeEventListener` / `dispatchEvent`
- `document.write` / `document.open` / `document.close`

不支持完整 HTML5 解析器、CSS 布局和盒模型；`getBoundingClientRect` 等几何接口为轻量占位或简单值。

### 事件模型

- 支持捕获、冒泡、`preventDefault`、`stopPropagation`。
- `isTrusted` 对真实注入输入为 `true`，对脚本 `dispatchEvent` 为 `false`。
- `document.readyState` 和页面生命周期事件由 `page.load` / `navigate` 驱动。
- `MutationObserver` 提供轻量实现，用于观察子节点变化。

### iframe 语义

- 未挂载到文档的 iframe，其 `contentWindow` 返回 `null`。
- 挂载后返回独立的 Window 风格对象，并包含构造函数/原型关系。
- 用于兼容瑞数、BOSS 等脚本的 iframe 环境检测。

---

## 4. 脚本执行与 `document.currentScript`

### `eval` 与页面脚本

- `ctx.eval(source, name=...)` 在当前全局作用域执行脚本。
- 页面加载的外部脚本与内联脚本按 HTML 解析顺序执行。
- `name` 会作为脚本资源名参与错误栈和 `currentScript` 查找。

例如：

```python
ctx.eval("window.__source = document.currentScript && document.currentScript.src;",
         name="https://example.com/app.js")
```

### 动态 `<script>`

在 `real_network=True` 下，向文档插入 `<script>`（通过 `appendChild` / `insertBefore`）会自动：

1. 外部 `src` 通过 `//net` 获取（同步完成）。
2. 内联脚本直接执行。
3. 执行期间设置 `document.currentScript`。
4. 分发 `load` / `error` 事件。
5. 支持嵌套脚本队列：当前脚本执行中插入的新脚本会排队，当前脚本结束后执行。
6. 非 2xx HTTP 响应触发 `error`。
7. 同一节点只执行一次（`script_started`）。

支持经典脚本类型；`type` 为非 JS 类型时按数据脚本跳过执行。

示例：

```python
ctx.eval("""
var s = document.createElement("script");
s.src = "https://example.com/security.js";
s.onload = function() { window.__loaded = true; };
s.onerror = function() { window.__error = true; };
document.head.appendChild(s);
""")
```

在离线模式下，应将脚本内容放入 `page.load` 的 `resources` 中，或手动 `ctx.eval`。

---

## 5. 时间与日期

### 逻辑时间模式（默认）

- 逻辑时钟从 0 开始，由 `advance/sleep/tick` 推进。
- `Date.now()` 和 `new Date()` 的读取按逻辑递增，避免脚本看到静止时间。
- 定时器按虚拟时间排序执行。
- `performance.now()` 与逻辑时钟保持同步。

```python
ctx.eval("window.log = []; setTimeout(() => log.push('100ms'), 100);")
ctx.advance(50)
print(ctx.eval("window.log"))  # []
ctx.advance(60)
print(ctx.eval("window.log"))  # ['100ms']
```

### 系统时间模式

```python
runtime = LengJingEngine.Runtime(time_mode="system")
# 或
runtime = LengJingEngine.Runtime(config={"time_mode": "system"})
```

系统时间模式下：

- `Date.now()` 使用真实系统时间。
- `ctx.sleep(ms)` 会真实等待。
- 真实网络请求本身由独立网络线程执行，仍需推进事件循环接收完成回调。

---

## 6. 错误处理

JS 运行时错误会被包装为 Python `LengJingEngine.JSError`：

```python
try:
    ctx.eval("not_a_function()", name="https://example.com/app.js")
except LengJingEngine.JSError as exc:
    print(str(exc))
```

脚本编译/运行错误还会记录到工具对象：

```js
__lengjing__.lastError
```

便于在页面脚本链中定位失败脚本。

---

## 7. 使用建议

- 页面脚本中优先用 `document.currentScript` 和 `name` 提供真实脚本 URL，许多风控脚本会校验调用栈。
- 真实网络请求完成后需要推进事件循环；不要假设 `fetch` 立即完成。
- 需要改变请求行为时，优先使用真实网络 + Python 侧 Cookie/代理控制，而不是在 JS 中硬编码响应。
- 涉及 DOM 检测时，尽量通过 `page.load` / `navigate` 真实解析与执行，不要只 `ctx.eval` 孤立代码。
- 需要动态脚本时，保持 `real_network=True` 并监听 `onload` / `onerror`。
