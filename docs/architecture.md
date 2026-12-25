# 架构设计

本文档描述 lengjing-engine 的模块划分、执行模型、线程与生命周期设计，以及它与 Chromium 构建系统的集成方式。

---

## 1. 目标与非目标

### 目标

- 在 CPython 进程中嵌入真实 Chromium V8 执行 JavaScript。
- 为每个页面提供隔离的浏览器环境（DOM/BOM、事件、存储、网络、定时器）。
- 支持真实 Chromium `//net` 网络传输、Cookie、重定向、取消和动态脚本加载。
- 通过 Python 显式控制时间、页面、输入、Cookie 和网络观测。
- 提供可复现的指纹 Profile 与反检测兼容层。
- 将站点案例与核心框架解耦，案例位于 `examples/`。

### 非目标

- 不实现完整浏览器 GUI、DevTools 和完整 HTML5/CSS 引擎。
- 不保证与真实 Chrome GPU/DSP 像素级一致。
- 不默认发起任何外部网络请求。
- 不提供自动绕过站点访问控制或验证码的策略。

---

## 2. 仓库结构

```text
lengjing-engine/
├─ BUILD.gn                  # Chromium GN 构建目标
├─ README.md
├─ CHANGELOG.md
├─ CONTRIBUTING.md
├─ docs/
├─ examples/                 # 类封装的案例脚本与资源
├─ tests/                    # M0–M4 回归测试
│  ├─ test_m0.py
│  ├─ test_m1.py
│  ├─ test_m2.py
│  ├─ test_m3.py
│  └─ test_m4.py
├─ tools/
│  ├─ build.ps1
│  ├─ gen_compat_shims.py
│  ├─ compat_data/
│  └─ oracle/
└─ src/
   ├─ core/
   ├─ dom/
   ├─ env/
   ├─ crypto/
   ├─ graphics/
   ├─ net/
   └─ python/
```

### `src/core`

| 文件 | 职责 |
|---|---|
| `runtime.{h,cc}` | V8 初始化、Isolate 创建/销毁、NetService 持有、全局平台初始化 |
| `context.{h,cc}` | JS Context、环境生命周期、eval、expose、navigate、事件循环入口 |
| `event_loop.{h,cc}` | 虚拟/系统时间、宏任务堆、微任务检查点、线程安全网络完成队列 |
| `profile.{h,cc}` | 默认指纹 Profile、合并、派生、校验 |
| `json.{h,cc}` | JSON 与 V8/Python 转换 |
| `convert.{h,cc}` | PyObject ↔ V8 值转换 |

### `src/dom`

| 文件 | 职责 |
|---|---|
| `dom.{h,cc}` | DomNode/DomRuntime、节点树、文档生命周期、安装绑定 |
| `dom_parser.inc` | HTML 解析、page.load、脚本执行、动态脚本调度 |
| `dom_bindings.inc` | Document/Node/Element/Canvas 原型方法绑定 |
| `dom_events.inc` | EventTarget、事件传播、事件对象、可信输入、扩展元素绑定 |

### `src/env`

| 文件 | 职责 |
|---|---|
| `environment.{h,cc}` | 全局对象、BOM、Cookie、Storage、工具对象、Window surface |
| `extra_apis.{h,cc}` | URL/Headers/Response/fetch/AbortController/WebSocket/Worker 等 |
| `extra_apis.inc` | navigator/document/misc 兼容层与插件/语言设置 |
| `indexed_db.inc` | 内存 IndexedDB 实现 |
| `compat_shims.inc` | 由生成器输出的浏览器兼容扩展脚本 |

### `src/crypto`

- `crypto.{h,cc}`：SubtleCrypto、摘要、HMAC、AES、PBKDF2/HKDF、随机数等。

### `src/graphics`

- `graphics.{h,cc}`：Canvas/WebGL/Audio 安装入口和上下文管理；
- `graphics_webgl.inc`：WebGL/WebGL2 参数模型；
- `graphics_audio.inc`：OfflineAudioContext/AudioNode 模型。

### `src/net`

| 文件 | 职责 |
|---|---|
| `net_service.{h,cc}` | Chromium `//net` 封装、网络线程、请求取消、生命周期同步 |
| `xhr.{h,cc}` | XMLHttpRequest 绑定、同步/异步传输、abort、事件派发 |

### `src/python`

- `module.cc`：CPython 扩展入口 `PyInit_LengJingEngine`，导出 `Runtime` / `Context` / `Fingerprint` / `JSError`。
- `py_compat.h`：Python C API 兼容宏。

---

## 3. 执行模型

### 3.1 Runtime 与 Isolate

- 每个 `Runtime` 创建一个 `v8::Isolate`。
- `Runtime` 首次创建时完成进程级初始化：`base::AtExitManager`、V8 platform、ICU、snapshot、线程池。
- `Runtime` 持有可选的 `NetService`，由 `config["real_network"]` 控制是否创建。
- `Runtime` 关闭后只标记 `closed_`，实际资源在对象销毁/Context 关闭时清理。

### 3.2 Context 与页面

- 一个 `Context` 对应一个页面：
  - 独立的 `v8::Context`；
  - 独立的 `ContextEnv`（URL、Cookie、Storage、Profile、事件循环、DOM、暴露对象等）；
  - 独立的 `EventLoop`。
- 同一 Runtime 可创建多个 Context，状态相互隔离。
- Context 创建时按顺序安装：
  1. 全局对象模板与命名属性处理；
  2. BOM、基础 Web API；
  3. 工具对象 `<tool_namespace>`；
  4. DomRuntime；
  5. 逻辑 Date；
  6. 原生方法原型清理；
  7. 兼容层 `compat_shims`。

### 3.3 EventLoop

- `EventLoop` 维护：
  - 定时器/宏任务最小堆；
  - 线程安全任务队列 `thread_tasks_`；
  - 挂起网络回调表 `net_pending_`。
- 逻辑模式下时间由 `Advance/Sleep/Tick` 推进，任务按虚拟到期时间执行；系统模式下按真实时间执行/等待。
- 每次执行任务后运行 V8 MicrotaskCheckpoint（按显式策略）。
- Python 与 JS 都可驱动事件循环。

### 3.4 GIL 与并发

- 进入 V8 调用前使用 `v8::Locker` 和 `Isolate::Scope`。
- 执行 JS/网络等待期间释放 Python GIL（`PyEval_SaveThread`），以便其他线程运行。
- 同一个 Context 不能被多个线程并发调用；推荐每线程独立 Runtime/Context。
- 不同 Runtime 的 Isolate 相互独立，可并行运行，但 ICU 时区/locale 为进程级共享。

---

## 4. 网络架构

### 4.1 NetService

`NetService` 基于 Chromium `//net`：

- 独占 `base::Thread`（网络线程）；
- 独立的 `net::URLRequestContext`；
- 支持同步 `Fetch` 和异步 `FetchAsync`；
- 每个请求创建 `net::URLRequest`，通过 `Delegate` 收集状态码、响应头、响应体；
- 取消接口按 request id 取消在途 URLRequest；
- 重定向由 `//net` 处理，最终 URL 写入响应。

当前配置：

- 关闭网络缓存；
- HTTP/2 与 QUIC 关闭（MVP 以 HTTP/1.1 为主）；
- 默认直连或按 `proxy` 参数使用固定代理规则；
- Cookie 业务交给 `ContextEnv` 的 Cookie Jar，避免 `//net` 与 JS 双重 Cookie 状态。

### 4.2 异步 XHR / fetch 完成流程

1. JS 调用 XHR.send / fetch。
2. 在 `EventLoop::RegisterNetPending` 注册 JS 回调（持有 V8 Handle，保存在 JS 线程侧）。
3. `NetService::FetchAsync` 将请求投递到网络线程。
4. 网络线程完成后，仅投递**纯数据** `(pending_id, NetResponse)` 到 EventLoop 线程安全队列。
5. JS 线程执行 `ResolveNetPending`，更新 XHR 状态、响应头、Set-Cookie，并派发事件或 resolve Promise。
6. V8 Handle 在 JS 线程释放。

### 4.3 生命周期清理

关闭页面或 Runtime 时保证不崩溃、不访问已释放 Isolate：

- `EventLoop::Shutdown()` 清理定时器、任务、挂起网络回调；
- `Context::~Context()` 在 V8 Locker/Isolate::Scope 下调用 Shutdown、重置 Context、释放 ContextEnv；
- `NetService::~NetService()`：
  1. 取消全部在途请求（`DoCancelAll`）；
  2. 等待在途任务计数归零；
  3. 执行 Teardown 销毁请求上下文；
  4. 停止并回收网络线程；
- 网络线程回调只持有纯数据结构，不直接持有 V8 Handle 或 Context 指针。

该流程由 `tests/test_m4.py` 的挂起网络销毁测试覆盖。

### 4.4 Cookie

- Cookie 存储在 `ContextEnv::cookies`（内存 map）；
- 请求前通过 `CookieHeader(url)` 生成 Cookie 头；
- 响应头中的 `Set-Cookie` 通过 `SetCookie(header, url)` 解析写入；
- `document.cookie` 读写同步到同一 Cookie Jar；
- 关闭 Context 即释放。

---

## 5. DOM 与脚本执行

### 5.1 页面加载

`__lengjing__.page.load(snapshot)` / `context.navigate` 将 HTML 交给 `DomRuntime::Load`：

- 解析 HTML 节点；
- 按文档顺序遇到 `<script>` 时执行；
- 外链脚本先查 `resources`，未命中且开启 `real_network` 时通过 `//net` 拉取；
- 处理页面生命周期事件与脚本错误。

### 5.2 动态 `<script>`

`appendChild` / `insertBefore` 插入脚本元素后，`ScheduleDynamicScripts` 收集未执行且已连接的脚本：

- 若当前正在执行脚本（`script_run_depth_ > 0`），先进入队列，等待当前脚本结束；
- 否则直接同步执行；
- `ExecuteDynamicScriptNow`：
  - 检查元素标签/连接状态/`script_started`；
  - 经典 JS 类型才执行，其他类型按数据块跳过；
  - 外部脚本通过缓存资源或 `//net` 同步获取；
  - 非 2xx 视为失败；
  - 调用 `RunScript` 并设置 `document.currentScript`；
  - 派发 `load` / `error` 事件；
- 支持嵌套加载（例如安全脚本动态插入 `rac.js`）。

### 5.3 节点生命周期

DOM 节点由 `DomNode` 树拥有；被 JS wrapper 引用但已从文档移除的节点移入 `orphans_` / `retired_` 保留，避免 wrapper 访问已释放内存。

---

## 6. 环境与指纹

### 6.1 Profile

- `Profile::Defaults()` 定义 Chrome 156 Windows x64 参数；
- `Merge` 合并覆盖字典；
- `Derive` 根据 UA 等派生/校正字段；
- `ContextEnv` 持有 Profile 副本，环境安装时读取。

### 6.2 兼容层

- `StripMethodPrototypes` 去掉方法自有 `prototype`，让函数形状贴近原生；
- `InstallCompatShims` 执行生成的 `compat_shims.inc`：
  - 补齐 Window API；
  - CSSStyleDeclaration / getComputedStyle；
  - iframe contentWindow；
  - 浏览器行为兼容。

`compat_shims.inc` 由 `tools/gen_compat_shims.py` 基于 `tools/compat_data` 生成。

### 6.3 加密与图形

- `crypto`：V8 上下文内安装 `crypto`、`Crypto`、`SubtleCrypto`，算法由 C++ 实现。
- `graphics`：Canvas/WebGL/Audio 以确定性参数模型为主，Profile 可覆盖关键返回值。
- `indexed_db.inc`：内存 IndexedDB，支持事务与事件模型。

---

## 7. 测试与工程化

- M0–M4 分层测试位于 `tests/`：
  - `test_m0`：基础能力
  - `test_m1`：事件循环与原生形状
  - `test_m2`：DOM/事件/XHR 记录
  - `test_m3`：Crypto/Graphics/存储
  - `test_m4`：真实网络/动态脚本/生命周期
- `tools/oracle`：Chrome 与 lengjing-engine 的形状差分探针。
- `tools/gen_compat_shims.py`：兼容层代码生成。
- `tools/build.ps1`：Windows 构建脚本。

更具体的开发流程见 [开发指南](development.md)。

---

## 8. 构建集成

- `BUILD.gn` 定义 `shared_library("lengjing_engine")`，输出 `output_name = "LengJingEngine"`，文件为 `LengJingEngine.pyd`。
- Chromium 根 `BUILD.gn` 添加构建入口：

```gn
group("lengjing_engine_all") {
  deps = [ "//lengjing_engine:lengjing_engine" ]
}
```

- Chromium 源树中的目录联接名必须为 `lengjing_engine`，指向本仓库目录 `lengjing-engine`。
- Python 路径通过 GN 参数覆盖：

```gn
lengjing_engine_python_include = "..."
lengjing_engine_python_lib = "..."
```

---

## 9. 后续架构方向

- M5：Worker 独立 isolate、完整 iframe/原型链、反检测一致性、真实渲染路径。
- M6：多 Python 版本 abi3 wheel、CI、自动化发布。
- 网络：HTTP/2、WebSocket、CORS/Streams 语义完善。
