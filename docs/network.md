# 网络能力

> [文档首页](index.md) › 网络能力

lengjing-engine 提供两套网络模式：

| 模式 | 配置 | 行为 |
|---|---|---|
| 记录器模式（默认） | `real_network=False` | 不创建真实连接；XHR/fetch 记录请求并返回空响应，适合离线签名和确定性测试 |
| 真实网络模式 | `real_network=True` | 通过 Chromium `//net` 发起真实请求，处理状态码、响应体、响应头、Set-Cookie、重定向和取消 |

真实网络后端位于 `src/net/net_service.cc`，每个 `Runtime` 创建一个独立的网络线程和 `net::URLRequestContext`。

---

## 1. 启用真实网络

```python
import LengJingEngine

with LengJingEngine.Runtime(
    config={
        "real_network": True,
        "proxy": "http://127.0.0.1:7890",
    }
) as runtime:
    ctx = runtime.new_context(url="https://example.com/")
    ...
```

`proxy` 可选；不传时使用直连。代理规则字符串交给 Chromium proxy rules 解析器。

---

## 2. XHR

```js
var xhr = new XMLHttpRequest();
xhr.open("POST", "https://example.com/api", true);
xhr.setRequestHeader("Content-Type", "application/json");
xhr.onreadystatechange = function() {
  if (xhr.readyState === 4) {
    window.__status = xhr.status;
    window.__text = xhr.responseText;
  }
};
xhr.onerror = function() { window.__err = true; };
xhr.send(JSON.stringify({a: 1}));
```

行为：

- `open(method, url, async)` 支持同步/异步；
- `setRequestHeader` 合并同名头；
- 异步 XHR 在 `real_network=True` 时进入网络队列，完成后通过事件循环触发 `readystatechange` / `load` / `loadend`；
- 传输错误触发 `error` / `loadend`；
- `timeout` 属性可设置；`abort()` 会取消请求并触发 `abort` / `loadend`；
- 响应头可用 `getResponseHeader(name)` / `getAllResponseHeaders()` 读取；
- `responseType` 提供基础属性保存，当前版本源码主要返回文本形式。

### 同步 XHR

同步 XHR（`open(..., false)`）在 `real_network=True` 时会阻塞当前 JS 调用线程直到完成，完成后立即返回结果。签名/挑战脚本中常见，但不建议用于长耗时请求。

### XHR 记录字段

无论是否启用真实网络，请求都会追加到 `__lengjing__.netLog.entries`：

```js
__lengjing__.netLog.entries[0]
// {
//   method, url, headers, cookieHeader, body, async, time
// }
```

---

## 3. fetch

`fetch(input, init)` 支持基本字符串 URL 和 `{method, headers, body, signal}`，返回 Promise：

```js
window.__result = null;
fetch("https://example.com/api", {
  method: "POST",
  headers: {"Content-Type": "application/json"},
  body: JSON.stringify({a: 1})
})
  .then(r => r.text())
  .then(text => { window.__result = text; })
  .catch(err => { window.__result = "ERR:" + err; });
```

响应对象支持：

- `status` / `statusText` / `ok` / `url` / `headers`
- `text()` / `json()` / `arrayBuffer()` / `clone()`

### AbortController

```js
const controller = new AbortController();
fetch("https://example.com/slow", {signal: controller.signal})
  .then(r => r.text())
  .then(t => window.__text = t)
  .catch(err => window.__err = String(err));

setTimeout(() => controller.abort(), 10);
```

当前实现中：

- `controller.abort()` 调用底层请求取消并设置 `signal.aborted`；
- 取消后的请求以错误结束；
- 事件循环继续执行其他任务。

---

## 4. 事件循环与异步网络

Python 代码调用 `fetch` 或异步 XHR 后，需要推进 Context 的事件循环：

```python
import time

ctx.eval("""
  window.__result = null;
  fetch("https://example.com/data")
    .then(r => r.text())
    .then(t => { window.__result = t; })
    .catch(e => { window.__result = "ERR:" + e; });
""")

for _ in range(100):
    ctx.advance(20)
    time.sleep(0.01)
    if ctx.eval("window.__result !== null"):
        break

print(ctx.eval("window.__result"))
```

也可以使用 `ctx.drain()` 或 `ctx.loop.advance()`；`ctx.sleep()` 在逻辑时间模式下只推进虚拟时间，不等待网络真实耗时。

> 真实网络线程独立于 Python 主线程。循环中同时推进事件循环并短暂 `time.sleep(...)`，给网络线程留出完成请求的时间。

---

## 5. Cookie

Cookie 存储在 Context 的内存 Cookie Jar 中，不落盘。

### 行为

- JS `document.cookie = ...` 写入；
- `document.cookie` 读取；
- XHR/fetch 自动附带当前 URL 匹配的 Cookie；
- 响应 `Set-Cookie` 自动写回内存 Cookie Jar；
- `ctx.navigate()` 同样应用响应 Cookie；
- 支持 `path`、`domain`、`max-age`/`expires`、`secure`、`HttpOnly` 等基础属性解析；
- 页面 URL 变化时按路径/域匹配。

### 读取 Cookie 头

JS 侧：

```js
__lengjing__.cookieHeader();
```

Python 侧通常在请求中通过 `document.cookie` 汇总后自行发送；`fetch`/XHR 会自动附加。

### 注意

- Cookie Jar 只存在于当前 `Context`，关闭后丢失。
- `document.cookie` 不会显示 `HttpOnly` Cookie；但同 Context 发出的请求可以携带。
- 需要跨 Context 复用 Cookie 时，由 Python 侧导出并重新设置。

---

## 6. 页面加载

### 6.1 `ctx.navigate(url, headers=None)`

需要 `real_network=True`：

```python
ctx = runtime.new_context()
result = ctx.navigate("https://example.com/page", headers={"Accept": "text/html"})
print(result)
```

流程：

1. 构造 GET 请求，附加 Context Cookie；
2. 通过 `//net` 同步请求；
3. 处理响应头 `Set-Cookie`；
4. 更新 Context 当前 URL；
5. 解析 HTML 并执行页面内脚本；
6. 返回 `{"status": ..., "url": ...}`。

`navigate` 当前是阻塞式 Python 调用，适合页面挑战/签名，不用于长期流式连接。

### 6.2 `__lengjing__.page.load(snapshot)`

适合使用 Python 已经获取的页面内容：

```python
ctx.expose({
    "baseURL": "https://example.com/page",
    "html": html_text,
    "headers": response_headers,
    "resources": {
        "https://example.com/app.js": app_js,
    },
}, "snapshot")
ctx.eval("__lengjing__.page.load(__lengjing__.data.snapshot)")
```

脚本资源查找顺序：

1. `resources` 中的完整 URL 或原始相对 key；
2. 若未命中且开启 `real_network=True`，使用 `//net` 获取；
3. 否则跳过脚本。

---

## 7. 动态 `<script>` 加载

在 `real_network=True` 下，通过 DOM 插入脚本会自动加载执行：

```js
var s = document.createElement("script");
s.src = "https://example.com/security.js";
s.onload = function() { window.__ok = true; };
s.onerror = function() { window.__err = true; };
document.head.appendChild(s);
```

支持：

- `appendChild` / `insertBefore` 插入外部或内联脚本；
- 设置 `document.currentScript`；
- 触发 `load` / `error`；
- 非 2xx HTTP 状态触发 `error`；
- 脚本执行中继续插入的脚本排队，当前脚本执行结束后按序执行；
- 同一 `<script>` 节点不会重复执行；
- 支持经典脚本类型（空、`text/javascript`、`application/javascript`、`text/ecmascript`、`application/ecmascript`、`text/jscript`）；其他 `type` 视为数据脚本。

示例：

```python
ctx.eval("""
var s = document.createElement('script');
s.src = 'https://example.com/security.js';
s.onload = function() { window.SECURITY_LOADED = 1; };
document.head.appendChild(s);
""")
print(ctx.eval("window.SECURITY_LOADED"))
```

该能力使 `security JS -> 动态加载 rac.js -> XHR 请求 -> 生成签名` 这类链路可以在 `real_network=True` 下自动完成，无需在 Python 中逐个转发内部请求。

---

## 8. 网络日志与调试

### `__lengjing__.netLog.entries`

在真实网络模式下，请求仍会记录到 `netLog`，便于检查签名 URL、请求头、Cookie、请求体和调用时机：

```python
entries = ctx.eval("__lengjing__.netLog.entries")
for entry in entries:
    print(entry["method"], entry["url"][:120])
```

### `LENGJING_ENGINE_TRACE_DOM`

设置后会在 stderr 打印 DOM 方法/访问器和脚本运行跟踪，用于定位脚本在 DOM 调用处失败的问题：

```powershell
$env:LENGJING_ENGINE_TRACE_DOM = "1"
python your_script.py
```

---

## 9. 生命周期与关闭清理

网络线程与 JS 线程由明确的生命周期协议管理：

1. 异步 XHR/fetch 先在 `EventLoop` 注册待完成回调，V8 Handle 保存在事件循环线程；
2. `//net` 工作线程只回传纯数据 `(pending_id, NetResponse)`；
3. 事件循环在 JS 线程执行回调并销毁对应 V8 Handle；
4. 关闭 Context 时，在 V8 Locker/Isolate Scope 下清理事件循环、挂起回调和 V8 对象；
5. 销毁 Runtime 时，`NetService` 先取消全部在途请求，等待在途任务计数归零，再销毁网络上下文与线程。

因此以下写法不需要额外等待：

```python
with LengJingEngine.Runtime(config={"real_network": True}) as runtime:
    ctx = runtime.new_context(url="https://example.com/")
    ctx.eval("fetch('https://example.com/slow');")
    ctx.close()
```

`tests/test_m4.py` 包含挂起网络请求关闭回归测试。

---

## 10. 当前限制

- 真实网络以 HTTP/1.1 为主；Chromium `//net` 会话中 HTTP/2 和 QUIC 默认关闭。
- 尚未实现 WebSocket 数据帧、完整 CORS/Streams 语义、HTTP 缓存和磁盘 Cookie。
- 代理支持使用 Chromium proxy rules，不包含 PAC 脚本与认证对话框。
- `navigate`、`page.load` 的资源抓取和动态脚本加载在当前版本中为阻塞式拉取；长连接/流式传输需等待后续里程碑。
- 真实网络返回结果仍受目标站点风控、Cookie、频率和脚本版本影响；案例中的重试/等待只是缓解瞬时 403，不代表绕过站点策略。
