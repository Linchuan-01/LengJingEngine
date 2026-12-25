# 路线图与已知边界

> [文档首页](index.md) › 路线图与边界

本文档记录 lengjing-engine 当前版本已完成的能力、尚未覆盖的边界和后续计划。

---

## 1. 里程碑

| 里程碑 | 状态 | 内容 |
|---|---|---|
| **M0** | 已完成 | V8/CPython 构建基座、Profile、值转换、基础工具对象、多 Context |
| **M1** | 已完成 | 事件循环、定时器、微任务、逻辑时间、expose、wrapNative、MessageChannel、原生函数形状 |
| **M2** | 已完成 | DOM lite、HTML 解析、page.load、事件传播、可信输入、XHR 记录器、Cookie Jar |
| **M3** | 已完成，部分保真 | WebCrypto、Canvas/WebGL、OfflineAudioContext、URL/Storage/IndexedDB、浏览器表面 |
| **M3.5** | 已完成首轮 | 参考案例验证：abogus、h5st、Union h5st、zp_stoken、nmpa、customs、tdc、tax、ouyeel 等 |
| **M4** | MVP 已完成 | 真实 `//net` fetch/XHR、Cookie、重定向、abort、navigate、动态脚本、挂起网络生命周期清理 |
| **M5** | 规划中 | Worker 独立 isolate、完整 iframe/原型链、反检测一致性、真实渲染/几何 |
| **M6** | 规划中 | 多版本 abi3 wheel、CI、发布自动化、文档站/制品管理 |

---

## 2. 当前已具备的能力

### 核心运行时

- 真实 V8 Isolate 执行 JavaScript；
- 多 Context 页面隔离；
- 逻辑/系统事件循环；
- Python 与 JS 双向数据/函数桥接；
- 内存 Cookie、localStorage、sessionStorage、IndexedDB。

### 真实网络（M4 MVP）

- Chromium `//net` 请求；
- fetch / XMLHttpRequest 异步完成；
- `Set-Cookie` 与 Cookie Jar；
- 重定向；
- AbortController / XHR.abort；
- `ctx.navigate` 页面加载；
- `page.load` 外部脚本资源加载；
- `appendChild` / `insertBefore` 动态 `<script>` 自动抓取执行、`load/error`、嵌套加载；
- 挂起请求的安全取消和线程/Isolate 清理。

### 环境与风控基础

- 默认 Chrome 156 Windows x64 Profile；
- Profile 合并、派生与校验；
- 常用 BOM/DOM/Web API；
- `compat_shims` 兼容层：缺失 API、CSSStyleDeclaration/getComputedStyle、iframe contentWindow；
- Canvas/WebGL/Audio 确定性模型；
- WebCrypto 常用算法；
- 可信 pointer/mouse 输入注入。

---

## 3. 当前已知边界

### DOM / 页面

- 不是完整 HTML5 解析器；
- 无完整 CSS 布局/盒模型，`getBoundingClientRect` 等几何能力有限；
- DOM wrapper 与部分集合接口的原型形状仍在 M5 继续对齐；
- `document.write` 行为是轻量实现；
- 无 DevTools/CDP 服务。

### 指纹与反检测

- Canvas/WebGL/Audio 主要是确定性模型，不是真实 GPU/DSP 渲染；
- 真实 Skia 光栅化、字体渲染、GPU 参数尚未接入；
- 缺失 API 按目标案例逐步补充，不是全量浏览器 polyfill；
- DNS/TLS/HTTP2 指纹与真实 Chrome 仍可能存在差异。

### 网络

- 当前以 HTTP/1.1 为主，HTTP/2 与 QUIC 关闭；
- WebSocket 是轻量占位，尚未实现真实帧传输；
- CORS、Streams、HTTP 缓存、磁盘 Cookie 未完整实现；
- Worker 是轻量模拟，不是完整多 isolate Worker；
- `navigate` 和动态脚本获取为阻塞式请求，不适合长连接/流式场景。

### 加密

- RSA、ECDSA、ECDH、Ed25519/X25519、完整 JWK 尚未完整实现；
- 依赖未实现算法的站点脚本需要扩展 C++/WebCrypto 支持。

### 打包与平台

- 当前构建针对 Windows x64；
- wheel 与 CPython ABI 绑定，需要按 Python 版本构建（或后续推进 abi3）；
- 源码构建依赖 Chromium checkout 与 depot_tools，不提供轻量 sdist；
- 同一进程多个 Runtime 共享 ICU timezone/locale。

---

## 4. 后续方向

### M5：环境保真与隔离

- Worker 独立 Isolate 与消息通道；
- iframe 跨窗口/原型链/生命周期完整对齐；
- DOM 包装对象原型链与 `instanceof` 行为；
- 更完整的 Canvas/WebGL/字体渲染路径；
- 扩展 anti-bot 形状一致性测试集。

### M4+：网络完善

- HTTP/2、QUIC 支持；
- WebSocket 帧与事件；
- CORS、Streams、请求/响应完整语义；
- 更完善的代理认证与请求取消语义。

### M6：工程与发布

- 多 CPython 版本 wheel / abi3；
- GitHub Actions 构建与回归；
- 发布脚本与版本管理；
- 文档站点或完整 GitHub Pages；
- 清理/统一第三方许可文件（Chromium/ICU/BoringSSL 等）。

---

## 5. 版本策略

- 当前版本：`0.1.0`
- 版本号遵循 `MAJOR.MINOR.PATCH`；
- 不兼容 API 变更递增 `MAJOR` 或 `MINOR` 并在 `CHANGELOG.md` 说明；
- 案例脚本和站点相关的更新不改变核心 API，但需在文档/案例说明中记录。
