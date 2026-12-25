# lengjing-engine 架构设计

## 1. 定位

`lengjing-engine`（导入名 `LengJingEngine`）是一个嵌入了 Chromium V8 的 CPython 浏览器运行时，目标是让前端风控/加密脚本在接近真实浏览器的环境中执行。

核心设计原则：

- 原生 V8 执行 JS，不使用 Node.js 或纯 JS 模拟器。
- 运行时状态隔离到 `Runtime` / `Context`，一页对应一个 `Context`。
- 默认使用确定性逻辑时钟与内存状态，便于自动化与回归。
- 显式开启 `real_network=True` 后，由 Chromium `//net` 发起真实网络请求。
- Python 只负责编排和 HTTP 重放；需要页面上下文的部分全部在 lengjing-engine 内完成。

非目标：

- 不提供完整图形界面或 DevTools。
- 不保证与真实 Chrome 的 Canvas/WebGL/Audio 字节级一致。
- 不默认自动访问外部网络。

## 2. 模块布局

```text
src/
├─ core/
│  ├─ runtime.{h,cc}      # V8 初始化、Isolate、全局 NetworkService
│  ├─ context.{h,cc}      # JS Context、环境生命周期、navigate
│  ├─ event_loop.{h,cc}   # 逻辑/系统时间、宏任务、微任务、线程安全网络完成队列
│  ├─ profile.{h,cc}      # 指纹配置与默认 Chrome 156 Win64 参数
│  ├─ json.{h,cc}         # JSON 与 V8/Python 转换
│  └─ convert.{h,cc}      # PyObject ↔ V8 值转换
├─ dom/
│  ├─ dom.{h,cc}          # DOM 节点、文档、解析入口
│  ├─ dom_parser.inc      # HTML 解析、脚本执行、动态脚本调度
│  ├─ dom_bindings.inc    # Document/Node/Element 原型绑定
│  └─ dom_events.inc      # 事件传播、可信输入、事件对象
├─ env/
│  ├─ environment.{h,cc}  # 全局对象、BOM、安全上下文、Cookie、Storage
│  ├─ extra_apis.{h,cc}   # fetch/AbortController/IDB/Worker/WebSocket 等
│  ├─ indexed_db.inc      # 内存 IndexedDB
│  ├─ compat_shims.inc    # 生成的原生环境兼容脚本
│  └─ extra_apis.inc      # 扩展 API 安装
├─ crypto/crypto.{h,cc}   # SubtleCrypto、摘要、HMAC、AES、KDF
├─ graphics/
│  ├─ graphics.{h,cc}     # Canvas/WebGL/Audio 入口
│  ├─ graphics_webgl.inc  # WebGL 参数模型
│  └─ graphics_audio.inc  # OfflineAudioContext 模型
├─ net/
│  ├─ net_service.{h,cc}  # Chromium //net URLRequest 封装与线程
│  └─ xhr.{h,cc}          # XMLHttpRequest 绑定
└─ python/module.cc       # CPython 扩展模块与类型
```

## 3. 执行模型

### 3.1 Runtime / Context

- `Runtime` 拥有一个 `v8::Isolate`、内存分配器和可选的 `NetService`。
- `Context` 拥有一个 `v8::Context`、`ContextEnv` 和一个 `EventLoop`。
- `Runtime` 可创建多个 `Context`；默认逻辑时钟下时间由 `ctx.advance(ms)` 推进。
- `ctx.eval(source, name)` 在页面全局作用域执行脚本，`to_py=True` 时把结果转成 Python 值。
- `ctx.expose(obj, name)` 将 Python 对象放入 `__lengjing__.data.<name>` 供 JS 读取。

### 3.2 EventLoop

- 微任务通过 V8 MicrotaskCheckpoint 执行。
- 宏任务包含定时器、`sleep`、Promise 回调和来自网络线程的完成通知。
- 逻辑时间模式按虚拟时钟排序执行任务，避免真实等待导致的时间指纹异常。
- 网络线程只能向 EventLoop 投递**纯数据**完成消息，不能直接操作 V8 对象。

### 3.3 网络完成与生命周期安全

所有网络对象遵循“JS 归属线程持有 V8 Handle”的约束：

- `NetService::Fetch/ FetchAsync` 运行在独立 `lengjing_engine-net` 线程。
- 异步 XHR/fetch 先在 `EventLoop::RegisterNetPending` 注册 JS 回调。
- 网络线程完成请求后仅投递 `(pending_id, NetResponse)` 到 EventLoop。
- EventLoop 在 JS 线程执行回调并销毁对应的 `v8::Global`。
- `Context::~Context` 在 V8 Locker/Isolate::Scope 下调用 `EventLoop::Shutdown()`，清理挂起回调、定时器和任务，再释放 Context 与环境。
- `NetService::~NetService` 会先取消全部在途请求，等待在途任务计数归零，再销毁请求上下文与网络线程。
- 因此关闭页面或销毁 Runtime 时不需要依赖调用方 sleep，未完成网络请求也会被安全取消。

## 4. 页面与脚本

### 4.1 page.load 与 navigate

`__lengjing__.page.load(snapshot)` 从离线快照加载页面：

```js
__lengjing__.page.load({
  baseURL: "https://example.com/page",
  html: "<html>...</html>",
  headers: [["Content-Type", "text/html"]],
  resources: { "https://example.com/app.js": "..." }
})
```

`ctx.navigate(url)` 通过 `//net` 获取 HTML、处理 `Set-Cookie`，并执行页面内脚本。

### 4.2 动态 `<script>` 加载

`real_network=True` 时，`appendChild` / `insertBefore` 插入 `<script>` 会触发：

- 外部 `src` 通过 `//net` 获取（同步完成）；
- 内联脚本直接执行；
- 执行时设置 `document.currentScript`；
- 分发 `load` / `error` 事件；
- 非 2xx HTTP 状态视为加载失败；
- 当前脚本执行期间新插入的脚本进入队列，等当前脚本结束后执行，支持 `security JS -> rac.js` 这类嵌套加载；
- `script_started` 防止同一脚本节点重复执行。

### 4.3 DOM

DOM 为轻量实现，覆盖加密脚本常见需求：

- HTML 解析、`querySelector`/`querySelectorAll`、`getElementById`/`getElementsByTagName`；
- `innerHTML`、`textContent`、`appendChild`/`insertBefore`/`removeChild`/`cloneNode`；
- `classList`、`style`/`getComputedStyle` 数据模型；
- 事件监听、冒泡/捕获、`isTrusted` 事件对象；
- 可信 pointer/mouse 输入由 Python `ctx.input` 注入。

不包含完整 HTML5 解析算法、CSS 布局、盒模型和真实几何计算。

## 5. 指纹与反检测基础

- 默认 Profile 提供 Chrome 156 Windows x64 的 navigator/screen/WebGL/Canvas 等参数。
- 关键原型声明的 descriptor、`toString`、构造函数名尽量对齐浏览器形态。
- `wrapNative` 可为 JS 提供可见的原生函数外观。
- `compat_shims.inc` 由 `tools/gen_compat_shims.py` 根据采集数据生成，补齐：
  - CSSStyleDeclaration/getComputedStyle 数据模型；
  - 缺失的 Window 属性与构造器；
  - iframe `contentWindow` 语义；
  - 部分浏览器 API 兼容实现。

## 6. 网络实现：`real_network`

启用方式：

```python
LengJingEngine.Runtime(config={
    "real_network": True,
    "proxy": "http://127.0.0.1:7890",  # 可选
})
```

能力：

- `fetch` 与 `XMLHttpRequest` 真实请求；
- 异步完成通过 EventLoop 注入；
- `Set-Cookie` 回写内存 Cookie Jar，`document.cookie` 保持真实页面语义；
- `AbortController` / `XHR.abort` 取消请求；
- `page.load` / `navigate` 获取缺失的外部脚本；
- `//net` 当前以 HTTP/1.1 为主。

默认 `real_network=False` 时保留离线记录器模式：不发真实网络，只记录 `netLog` 并返回空响应，适合确定性测试与签名分析。

## 7. 测试与验证

- `tests/test_m0.py`–`test_m4.py` 覆盖核心 API、事件循环、DOM、加密/图形模型和真实网络。
- `test_m4` 同时覆盖真实 fetch/XHR、Cookie、重定向、abort、`navigate`、动态脚本与挂起网络销毁。
- `tools/oracle` 提供 Chrome 侧探针脚本，可与 lengjing_engine 同脚本输出做形状差分。

## 8. 路线图

| 里程碑 | 状态 | 内容 |
|---|---|---|
| M0 | 完成 | V8/CPython 构建基座、Profile、基础工具 |
| M1 | 完成 | 事件循环、BOM、工具对象、wrapNative |
| M2 | 完成 | DOM lite、page.load、事件、可信输入、XHR 记录器 |
| M3 | 完成 | WebCrypto、Canvas/WebGL/Audio 确定性模型 |
| M3.5 | 基本完成 | 首批参考案例；税务/欧冶仍有站点环境差异 |
| M4 | MVP 完成 | 真实 `//net` fetch/XHR、Cookie、取消、页面加载、动态脚本、生命周期清理 |
| M5 | 未展开 | Worker 独立 isolate、完整 iframe/反检测、真实渲染 |
| M6 | 未展开 | abi3/多版本 wheel、CI、发布自动化 |
