<h1 align="center">lengjing-engine</h1>

<p align="center"><strong>Python 原生的 V8 浏览器运行时 · 棱镜引擎</strong><br>在真实 V8 Isolate 中加载页面、执行前端加密与风控脚本</p>

<p align="center">
  <img src="https://img.shields.io/badge/Runtime-Python%20%2B%20V8-4f46e5?style=flat-square&labelColor=111827" alt="Runtime">
  <img src="https://img.shields.io/badge/Python-3.10%20%7C%203.13-2563eb?style=flat-square&labelColor=111827" alt="Python">
  <img src="https://img.shields.io/badge/Version-0.1.0-0f766e?style=flat-square&labelColor=111827" alt="Version">
  <img src="https://img.shields.io/badge/Import-LengJingEngine-7c3aed?style=flat-square&labelColor=111827" alt="Import">
  <img src="https://img.shields.io/badge/Cases-10%20%E4%B8%AA-ef4444?style=flat-square&labelColor=111827" alt="Cases">
  <img src="https://img.shields.io/badge/Network-real__network-0ea5e9?style=flat-square&labelColor=111827" alt="Network">
  <img src="https://img.shields.io/badge/%E7%94%A8%E9%80%94-%E5%AD%A6%E4%B9%A0%E7%A0%94%E7%A9%B6%E4%B8%93%E7%94%A8-64748b?style=flat-square&labelColor=111827" alt="Use">
</p>

<p align="center">
  <a href="#快速开始"><strong>快速开始</strong></a> ·
  <a href="#核心概念"><strong>核心概念</strong></a> ·
  <a href="#使用指南"><strong>使用指南</strong></a> ·
  <a href="#从零运行一个站点脚本"><strong>实战流程</strong></a> ·
  <a href="#实战案例"><strong>实战案例</strong></a> ·
  <a href="#api-速览"><strong>API 速览</strong></a> ·
  <a href="#文档导航"><strong>文档导航</strong></a>
</p>

<p align="center">
  远程仓库：<a href="https://github.com/Linchuan-01/LengJingEngine">https://github.com/Linchuan-01/LengJingEngine</a>（默认分支 <code>main</code>）
</p>

---

## 简介

**lengjing-engine（棱镜引擎）** 是一个嵌入 CPython 的 Chromium V8 浏览器运行时，用于执行、分析和复现依赖浏览器环境的 JavaScript。

它不启动浏览器，也不使用简化 JS 模拟器：每个页面都在独立的 V8 Isolate 中运行，自带 DOM/BOM、事件循环、Cookie/Storage、WebCrypto、Canvas/WebGL/Audio 环境，并可按需启用 Chromium `//net` 真实网络。

### 核心亮点

| 能力 | 你将获得 |
|---|---|
| **真实 V8 执行** | 完整支持现代 JS、Promise、async、class、WebCrypto、混淆代码与 JSVMP |
| **页面级隔离** | 一个 `Context` 对应一个页面，独立 DOM、Cookie、Storage、事件循环和网络状态 |
| **浏览器环境** | BOM、DOM、事件、CSSStyleDeclaration、iframe 语义、可信输入和兼容层 |
| **页面加载** | `page.load` 离线执行 HTML 与脚本；`ctx.navigate` 通过 `//net` 加载真实页面 |
| **真实网络** | fetch/XHR、Cookie Jar、重定向、Abort、代理、请求记录与挂起请求安全清理 |
| **动态脚本** | `appendChild`/`insertBefore` 自动加载 `<script>`，支持嵌套脚本、`load/error` 与 `currentScript` |
| **指纹控制** | 内置 Chrome 156 Windows x64 Profile，支持深合并覆盖、导出和校验 |
| **加密与图形** | SubtleCrypto、Canvas 2D、WebGL/WebGL2 参数模型、OfflineAudioContext |
| **可观测性** | `netLog`、`JSError` 调用栈、DOM 跟踪、可信输入、事件循环手动推进 |
| **案例驱动** | 10 个可直接运行的参考案例和完整端到端响应输出 |

### 适用场景

- 分析、调试和复现前端 JS 加密、签名、设备指纹和风控脚本
- 在 Python 中运行依赖 DOM/BOM/WebCrypto/Canvas/WebGL 的混淆或虚拟机代码
- 为安全测试构造可控的浏览器环境与指纹
- 让站点安全脚本在页面上下文中自动完成请求、行为上报、token 生成
- 作为 Python 项目的嵌入式 JS 浏览器运行时

> **合规提示**：本项目仅用于合法授权的安全研究、互操作性和学习用途。请遵守目标网站服务条款及所在地法律法规，勿用于未授权访问或攻击。

---

## 快速开始

### 安装

```bash
pip install lengjing-engine
```

导入名为 **`LengJingEngine`**（不带下划线）：

```python
import LengJingEngine

print(LengJingEngine.__version__)
```

| 项目 | 要求 |
|---|---|
| 操作系统 | Windows x64（当前已验证构建） |
| Python | CPython 3.10 / 3.13，请使用匹配当前 Python 版本的 wheel |
| 导入名 | `LengJingEngine` |
| 发行名 | `lengjing-engine` |

### 第一个程序

```python
import LengJingEngine

with LengJingEngine.Runtime() as runtime:
    ctx = runtime.new_context(url="https://example.com/")

    print(ctx.eval("1 + 2"))                       # 3
    print(ctx.eval("[1, 2, 3].map(x => x * 2)"))    # [2, 4, 6]
    print(ctx.eval("navigator.userAgent"))
    print(ctx.eval("navigator.webdriver"))          # False

    ctx.eval("""
        document.documentElement.innerHTML = `
          <html><body>
            <div id="app" class="card">Hello</div>
          </body></html>
        `;
    """)
    print(ctx.eval("document.getElementById('app').textContent"))  # Hello

    ctx.close()
```

### 加载页面脚本

如果已经有 HTML 和 JS 内容，用 `page.load` 在页面上下文中执行：

```python
import LengJingEngine

with LengJingEngine.Runtime() as runtime:
    ctx = runtime.new_context(url="https://example.com/")
    ctx.expose(
        {
            "baseURL": "https://example.com/",
            "html": (
                "<html><head>"
                '<script src="https://example.com/app.js"></script>'
                "</head><body></body></html>"
            ),
            "headers": [],
            "resources": {
                "https://example.com/app.js": "window.APP_LOADED = true;",
            },
        },
        "snapshot",
    )
    ctx.eval("__lengjing__.page.load(__lengjing__.data.snapshot)")
    print(ctx.eval("window.APP_LOADED"))  # True
    ctx.close()
```

### 发送真实网络请求

```python
import time
import LengJingEngine

with LengJingEngine.Runtime(config={"real_network": True}) as runtime:
    ctx = runtime.new_context(url="https://example.com/")
    ctx.eval("""
        window.__result = "";
        fetch("https://example.com/api/data")
          .then(r => r.text())
          .then(t => { window.__result = t; })
          .catch(e => { window.__result = "ERR:" + e; });
    """)

    # 真实网络在独立线程完成：推进事件循环，同时给网络线程时间
    for _ in range(100):
        ctx.advance(20)
        time.sleep(0.01)
        if ctx.eval("window.__result !== ''"):
            break

    print(ctx.eval("window.__result"))
    ctx.close()
```

> 默认 `real_network=False` 时不会建立真实连接，只记录请求到 `netLog` 并返回空响应；需要在 Python 侧自行发送请求。

---

## 核心概念

| 概念 | 说明 |
|---|---|
| `Runtime` | 管理一个 V8 Isolate、默认 Profile、配置和可选的 Chromium `//net` 服务 |
| `Context` | 一个页面实例：独立 DOM/BOM、事件循环、Cookie、Storage、网络状态 |
| `Fingerprint` | 浏览器指纹配置；内置 Chrome 156 Windows x64，可合并覆盖和校验 |
| `EventLoop` | 定时器、微任务、Promise、异步网络回调的调度器 |
| `real_network` | 是否通过 Chromium `//net` 发起真实请求，默认 `False` |
| `__lengjing__` | 默认注入的 JS 工具对象，提供 `data`/`page`/`netLog`/`input`/`eventLoop` |
| `JSError` | JS 编译/运行错误及导航失败的 Python 异常类型 |

### 两种工作模式

| 模式 | 配置 | 适用场景 | 网络行为 |
|---|---|---|---|
| 离线记录模式 | `real_network=False`（默认） | 计算签名、分析参数、确定性测试 | 不连接网络；请求记录到 `netLog`，返回空响应 |
| 真实网络模式 | `real_network=True` | 页面脚本自动请求、行为上报、动态脚本加载 | 通过 Chromium `//net` 完成 fetch/XHR/navigate |

---

## 使用指南

### 1. 执行 JavaScript 与类型转换

`ctx.eval(source, name="", to_py=False)` 在页面全局作用域执行脚本，并把返回值转换为 Python 对象：

```python
import LengJingEngine

with LengJingEngine.Runtime() as runtime:
    ctx = runtime.new_context()

    print(ctx.eval("42"))                     # int: 42
    print(ctx.eval("'hello'"))                # str: "hello"
    print(ctx.eval("[1, 2, 3]"))              # list: [1, 2, 3]
    print(ctx.eval("({name: 'test'})"))       # dict: {'name': 'test'}

    # 带资源名的执行，错误栈会显示对应脚本 URL
    try:
        ctx.eval("throw new Error('boom')", name="https://example.com/app.js")
    except LengJingEngine.JSError as exc:
        print(exc)

    ctx.close()
```

### 2. DOM 与事件

支持常见 DOM API：元素创建、`innerHTML`、选择器、属性、`classList`、`style`、事件监听与冒泡：

```python
import LengJingEngine

with LengJingEngine.Runtime() as runtime:
    ctx = runtime.new_context(url="https://example.com/")
    ctx.eval("""
        document.documentElement.innerHTML = `
          <html><body>
            <div id="app" class="card" data-id="7">Hello</div>
          </body></html>
        `;

        window.__clicks = 0;
        const el = document.getElementById("app");
        el.addEventListener("click", () => { window.__clicks += 1; });
        el.dispatchEvent(new Event("click", { bubbles: true }));
    """)
    print(ctx.eval("document.querySelector('.card').dataset.id"))  # 7
    print(ctx.eval("document.getElementById('app').className"))  # card
    print(ctx.eval("window.__clicks"))  # 1
    ctx.close()
```

> `innerHTML` 只构建 DOM，不执行脚本；需要执行页面脚本请使用 `page.load` 或 `navigate`。

### 3. 页面加载：page.load 与 navigate

| 方法 | 网络要求 | 行为 | 适用场景 |
|---|---|---|---|
| `ctx.eval(source, name=...)` | 无 | 直接执行 JS | 独立函数、表达式、调试 |
| `ctx.expose()` + `__lengjing__.page.load(snapshot)` | 可选 `real_network` | 解析 HTML、执行脚本、加载 `resources` | 已有 HTML/JS，离线执行 |
| `ctx.navigate(url, headers=None)` | 必须 `real_network=True` | `//net` 获取 HTML、执行脚本、同步 URL/Cookie | 真实页面加载 |

`page.load` 的 `snapshot` 结构：

```javascript
__lengjing__.page.load({
  baseURL: "https://example.com/page",
  html: "<html><body><script src='/app.js'></script></body></html>",
  headers: [["Content-Type", "text/html"]],
  resources: {
    "https://example.com/app.js": "window.loaded = true;",
    "/inline.js": { body: "window.inline = 1;" }
  }
});
```

- `resources` 的值可以是字符串或 `{body: "..."}`。
- 未在 `resources` 中的外链脚本，在 `real_network=True` 时通过 `//net` 获取。
- `document.currentScript` 会在脚本执行期间指向对应脚本节点。
- 页面解析会执行内联和外链脚本，并触发脚本执行相关事件。

### 4. Python 与 JavaScript 互操作

`ctx.expose()` 将 Python 数据或函数注入 `__lengjing__.data`：

```python
import LengJingEngine

with LengJingEngine.Runtime() as runtime:
    ctx = runtime.new_context()

    ctx.expose(42, "answer")
    ctx.expose({"html": "<html></html>"}, "snapshot")
    ctx.expose(lambda msg: print("JS:", msg), "log")
    ctx.expose({"a": 1, "b": 2})

    print(ctx.eval("__lengjing__.data.answer"))             # 42
    print(ctx.eval("__lengjing__.data.snapshot.html"))      # <html></html>
    print(ctx.eval("__lengjing__.data.a + __lengjing__.data.b"))  # 3
    ctx.eval("__lengjing__.data.log('hello from JS')")
    ctx.close()
```

可调用对象会作为 JS 函数桥接，适合日志回调、Python 侧决策或数据供给。

### 5. 事件循环与异步等待

默认使用逻辑时间；定时器、Promise 微任务和异步网络回调都需要推进：

```python
import time
import LengJingEngine

with LengJingEngine.Runtime() as runtime:
    ctx = runtime.new_context()
    ctx.eval("""
        window.log = [];
        setTimeout(() => log.push("macro-100"), 100);
        setTimeout(() => log.push("macro-200"), 200);
        Promise.resolve().then(() => log.push("micro"));
    """)
    ctx.advance(250)
    print(ctx.eval("window.log"))
    # ['micro', 'macro-100', 'macro-200']
    ctx.close()
```

| 方法 | 用途 |
|---|---|
| `ctx.advance(ms)` | 推进逻辑时钟并执行到期任务 |
| `ctx.sleep(ms)` | 逻辑模式推进虚拟时间；系统模式等待真实时间 |
| `ctx.tick(ms)` | `advance` 的别名 |
| `ctx.drain()` | 执行当前到期任务，不额外推进时间 |
| `ctx.drain_microtasks()` | 仅执行 Promise/微任务 |
| `__lengjing__.eventLoop.advance(ms)` | JS 侧驱动事件循环 |

**真实网络等待**：

```python
for _ in range(100):
    ctx.advance(20)
    time.sleep(0.01)
    if done:
        break
```

逻辑时间只推进 JS 虚拟时钟，不会等待真实网络耗时；同时 `time.sleep` 让网络线程完成请求并投递回调。

系统时间模式：

```python
runtime = LengJingEngine.Runtime(time_mode="system")
# 或
runtime = LengJingEngine.Runtime(config={"time_mode": "system"})
```

### 6. 网络：Cookie、XHR、fetch、Abort

#### XHR

```javascript
var xhr = new XMLHttpRequest();
xhr.open("POST", "https://example.com/api", true);
xhr.setRequestHeader("Content-Type", "application/json");
xhr.onload = function() {
  window.__status = xhr.status;
  window.__text = xhr.responseText;
};
xhr.onerror = function() { window.__error = true; };
xhr.send(JSON.stringify({a: 1}));
```

#### fetch

```javascript
window.__data = null;
fetch("https://example.com/api", {
  method: "POST",
  headers: {"Content-Type": "application/json"},
  body: JSON.stringify({a: 1})
})
  .then(r => r.text())
  .then(t => { window.__data = t; })
  .catch(e => { window.__data = "ERR:" + e; });
```

#### Cookie

```python
import LengJingEngine

with LengJingEngine.Runtime() as runtime:
    ctx = runtime.new_context(url="https://example.com/")
    ctx.eval("document.cookie = 'token=abc; path=/';")
    print(ctx.eval("document.cookie"))
    ctx.close()
```

Cookie 保存在当前 Context 的内存 Cookie Jar 中；fetch/XHR/navigate 会自动附加请求 Cookie，并处理响应 `Set-Cookie`。详见 [docs/network.md](docs/network.md)。

### 7. 动态脚本自动加载

`real_network=True` 时，通过 DOM 插入的 `<script>` 会自动加载和执行：

```python
import time
import LengJingEngine

with LengJingEngine.Runtime(config={"real_network": True}) as runtime:
    ctx = runtime.new_context(url="https://example.com/")
    ctx.eval("""
        var s = document.createElement("script");
        s.src = "https://example.com/security.js";
        s.onload = function() { window.__loaded = true; };
        s.onerror = function() { window.__error = true; };
        document.head.appendChild(s);
    """)
    for _ in range(50):
        ctx.advance(20)
        time.sleep(0.01)
    print(ctx.eval("window.__loaded"))
    ctx.close()
```

- 支持 `appendChild` / `insertBefore` 插入的外部或内联经典脚本；
- 执行期间设置 `document.currentScript`；
- 触发 `load` / `error` 事件；非 2xx 触发 `error`；
- 嵌套脚本在当前脚本执行结束后按序处理，例如安全脚本动态加载 `rac.js`。

### 8. 指纹与环境配置

```python
import json
import LengJingEngine

fp = LengJingEngine.Fingerprint.chrome156_win64()
print(json.dumps(fp.to_dict(), ensure_ascii=False, indent=2))

fp = fp.merge({
    "navigator": {
        "userAgent": (
            "Mozilla/5.0 (Windows NT 10.0; Win64; x64) "
            "AppleWebKit/537.36 (KHTML, like Gecko) Chrome/156.0.0.0 Safari/537.36"
        ),
        "platform": "Win32",
        "language": "zh-CN",
        "languages": ["zh-CN", "en-US"],
        "hardwareConcurrency": 8,
        "deviceMemory": 8,
    },
    "screen": {"width": 1920, "height": 1080, "colorDepth": 24},
    "webgl": {
        "UNMASKED_VENDOR_WEBGL": "Google Inc. (NVIDIA)",
        "UNMASKED_RENDERER_WEBGL": (
            "ANGLE (NVIDIA, NVIDIA GeForce RTX 3060 Direct3D11 vs_5_0 ps_5_0, D3D11)"
        ),
    },
    "canvas": {"toDataURL": {"png": "data:image/png;base64,..."}},
    "timezone": "Asia/Shanghai",
    "locale": "zh-CN",
})

print(fp.validate())
runtime = LengJingEngine.Runtime(fingerprint=fp, config={"timezone": "Asia/Shanghai"})
```

> 时区与 locale 是进程级 V8/ICU 设置；需要不同时区时使用多进程。

### 9. WebCrypto、Canvas 与 Audio

```python
import LengJingEngine

with LengJingEngine.Runtime() as runtime:
    ctx = runtime.new_context()
    ctx.eval("""
        window.__hash = "";
        crypto.subtle.digest("SHA-256", new TextEncoder().encode("hello"))
          .then(buf => {
            window.__hash = Array.from(new Uint8Array(buf))
              .map(b => b.toString(16).padStart(2, "0"))
              .join("");
          });
    """)
    ctx.advance(10)
    print(ctx.eval("window.__hash"))

    print(ctx.eval("crypto.getRandomValues(new Uint8Array(8)).length"))
    print(ctx.eval("document.createElement('canvas').getContext('2d') !== null"))
    ctx.close()
```

支持常用 SubtleCrypto 摘要/HMAC/AES/PBKDF2/HKDF、Canvas 2D、WebGL/WebGL2 参数模型、OfflineAudioContext。详见 [docs/environment.md](docs/environment.md) 和 [docs/python-api.md](docs/python-api.md)。

### 10. 可信输入（滑块/验证码）

```python
import LengJingEngine

with LengJingEngine.Runtime() as runtime:
    ctx = runtime.new_context(url="https://example.com/")
    ctx.eval("""
        __lengjing__.input.dispatchPointerEvent({
          type: "pointerdown",
          target: document.body,
          clientX: 50,
          clientY: 300,
          button: 0,
          buttons: 1,
          pointerId: 1,
          pointerType: "mouse",
          isPrimary: true
        });
        __lengjing__.input.dispatchMouseEvent({
          type: "mousemove",
          target: document,
          clientX: 175,
          clientY: 302,
          button: 0,
          buttons: 1
        });
        __lengjing__.input.dispatchMouseEvent({
          type: "mouseup",
          target: document,
          clientX: 175,
          clientY: 302,
          button: 0,
          buttons: 0
        });
    """)
    ctx.close()
```

可信输入的 `isTrusted` 为 `true`，脚本 `dispatchEvent` 为 `false`。示例见 [examples/lengjing_engine_tdc.py](examples/lengjing_engine_tdc.py)。

### 11. 调试与观测

#### 请求观测

```python
import json
import LengJingEngine

with LengJingEngine.Runtime() as runtime:
    ctx = runtime.new_context()
    ctx.eval("""
        var xhr = new XMLHttpRequest();
        xhr.open("POST", "https://api.example.com/query", false);
        xhr.setRequestHeader("Content-Type", "application/json");
        xhr.send(JSON.stringify({a: 1}));
    """)
    entries = ctx.eval("__lengjing__.netLog.entries")
    print(json.dumps(entries, ensure_ascii=False, indent=2))
    ctx.close()
```

#### 错误与跟踪

- `ctx.eval(..., name="https://example.com/app.js")`：错误栈显示脚本名
- `LengJingEngine.JSError`：捕获 JS 异常
- `__lengjing__.lastError`：脚本内读取最近脚本错误
- `LENGJING_ENGINE_TRACE_DOM=1`：打印 DOM 调用与脚本执行跟踪
- 更多排查：[docs/troubleshooting.md](docs/troubleshooting.md)

---

## 从零运行一个站点脚本

下面是一个通用工作流，适用于分析、复现和运行站点安全脚本。

### 第 1 步：准备页面与脚本

用 `requests` 或浏览器开发者工具获取页面 HTML、安全脚本、接口参数：

```python
import requests

PAGE_URL = "https://example.com/page"
SCRIPT_URL = "https://example.com/static/security.js"

html = requests.get(PAGE_URL, timeout=20).text
script = requests.get(SCRIPT_URL, timeout=20).text
```

### 第 2 步：构造浏览器环境

```python
import LengJingEngine

environment = {
    "navigator": {
        "userAgent": (
            "Mozilla/5.0 (Windows NT 10.0; Win64; x64) "
            "AppleWebKit/537.36 (KHTML, like Gecko) Chrome/156.0.0.0 Safari/537.36"
        ),
        "language": "zh-CN",
        "languages": ["zh-CN"],
        "platform": "Win32",
        "hardwareConcurrency": 8,
    },
    "location": {
        "href": PAGE_URL,
        "origin": "https://example.com",
        "protocol": "https:",
        "host": "example.com",
        "hostname": "example.com",
        "port": "",
        "pathname": "/page",
        "search": "",
        "hash": "",
    },
}
```

### 第 3 步：在页面上下文执行脚本

```python
with LengJingEngine.Runtime(
    fingerprint=environment,
    config={"timezone": "Asia/Shanghai"},
) as runtime:
    ctx = runtime.new_context(url=PAGE_URL)
    ctx.expose(
        {
            "baseURL": PAGE_URL,
            "html": html,
            "headers": [],
            "resources": {SCRIPT_URL: script},
        },
        "snapshot",
    )
    ctx.eval("__lengjing__.page.load(__lengjing__.data.snapshot)")

    # 页面脚本完成初始化后，通过 netLog 观察它发起的请求
    entries = ctx.eval("__lengjing__.netLog.entries")
    print(entries)
    ctx.close()
```

### 第 4 步：选择离线或真实网络模式

- **离线模式**（默认）：从 `netLog` 得到 JS 构造的请求参数、签名和 body，由 Python/`requests` 在真实会话中发送；适合精确控制代理、Cookie、TLS 与重试。
- **真实网络模式**：如果脚本需要自动完成 `request_algo`、`behavior_report`、`rac.js` 等依赖链，在创建 Runtime 时设置 `config={"real_network": True}`，然后推进事件循环等待脚本完成。
- **动态脚本**：脚本内部插入的 `<script>` 只有在 `real_network=True` 时才会自动拉取执行；离线场景需提前把脚本放进 `resources` 或手动 `ctx.eval`。

完整案例：

- [京东 h5st 案例](examples/lengjing_engine_h5st.py)
- [京东联盟真实网络自动链路](examples/lengjing_engine_union_h5st.py)
- [抖音 abogus](examples/lengjing_engine_abogus.py)
- [BOSS zp_stoken](examples/lengjing_engine_zp_stoken.py)

更多案例规则见 [examples/README.md](examples/README.md)。

---

## 架构概览

<p align="center">
  <img src="assets/architecture.svg" alt="lengjing-engine architecture" width="100%">
</p>

- **Python 侧**：创建 `Runtime`、配置 `Fingerprint`、获取 `Context`、执行/暴露/推进事件循环。
- **C++ 核心**：V8 Isolate/Context、DOM/BOM、事件循环、Crypto/Graphics、兼容层和 `NetService`。
- **页面侧**：真实站点 JavaScript、DOM/事件、安全脚本、动态脚本与网络请求。
- **网络**：可选 Chromium `//net`；异步完成回调由事件循环线程安全管理，关闭页面时自动取消挂起请求。

详细设计：[docs/architecture.md](docs/architecture.md)。

---

## 项目结构

```text
lengjing-engine/
├─ assets/                  # Logo、架构图
├─ docs/                    # 文档中心与 API/指南
├─ examples/                # 类封装的案例与资源
├─ tests/                   # M0–M4 回归测试
├─ tools/                   # 兼容层数据与形状探针
└─ src/
   ├─ core/                 # Runtime / Context / EventLoop / Profile / JSON
   ├─ dom/                  # DOM、解析器、脚本调度、事件
   ├─ env/                  # BOM、兼容层、扩展 Web API、IndexedDB
   ├─ crypto/               # WebCrypto
   ├─ graphics/             # Canvas / WebGL / Audio
   ├─ net/                  # Chromium //net、XHR
   └─ python/               # LengJingEngine CPython 扩展入口
```

---

## 实战案例

所有案例统一使用类封装与 `run()` 入口，资源位于 `examples/assets/`，默认输出完整响应（JSON 格式化，不截断）。

### 安装依赖

```powershell
python -m pip install lengjing-engine requests curl_cffi
```

### 运行案例

```powershell
python examples\lengjing_engine_abogus.py
python examples\lengjing_engine_h5st.py
python examples\lengjing_engine_union_h5st.py
python examples\lengjing_engine_zp_stoken.py
python examples\lengjing_engine_nmpa.py
python examples\lengjing_engine_customs.py
python examples\lengjing_engine_tax.py
python examples\lengjing_engine_tdc.py
python examples\lengjing_engine_ouyeel.py
```

| 文件 | 类 | 说明 | 当前状态 |
|---|---|---|---|
| `lengjing_engine_abogus.py` | `AbogusExample` | 抖音 `a_bogus` / bdms 与详情接口 | HTTP 200 |
| `lengjing_engine_h5st.py` | `JdH5stExample` | 京东主站 h5st（线上 `0.1.4` + `ParamsSign`） | HTTP 200，`code=0` |
| `lengjing_engine_union_h5st.py` | `UnionH5stExample` | 京东联盟 `unionSearchRecommend` 真实网络自动链路 | `code=200` |
| `lengjing_engine_zp_stoken.py` | `BossZpStokenExample` | BOSS `__zp_stoken__` + 职位查询 | `code=0` |
| `lengjing_engine_nmpa.py` | `NmpaSearchExample` | 药监局查询 | `code=200` |
| `lengjing_engine_customs.py` | `CustomsExample` | 海关瑞数完整链路 | HTTP 200 |
| `lengjing_engine_tax.py` | `TaxExample` | 重庆税务瑞数验证码查询 | `state=0`（需 OCR） |
| `lengjing_engine_tdc.py` | `TdcExample` | 腾讯 TDC 滑块验证码 | 受站点策略影响 |
| `lengjing_engine_ouyeel.py` | `OuyeelExample` | 欧冶瑞数查询 | 生成签名并重放 |
| `LengJingEngineRuishu.py` | `RuishuSolver` | 瑞数双 Cookie 求解辅助类 | 辅助模块 |

站点脚本、接口参数和风控策略会变化，以上状态为最近一次验证结果；详细说明见 [examples/README.md](examples/README.md)。

---

## API 速览

### Python API

```python
import LengJingEngine

with LengJingEngine.Runtime(
    fingerprint=None,
    config={"real_network": False, "proxy": "", "timezone": "Asia/Shanghai"},
    tool_namespace="__lengjing__",
    time_mode="",
) as runtime:
    ctx = runtime.new_context(url="https://example.com/")
    value = ctx.eval("1 + 2")
    ctx.expose({"key": "value"}, "data")
    result = ctx.navigate("https://example.com/")
    ctx.close()
```

| 对象 | 方法 / 属性 | 说明 |
|---|---|---|
| `Runtime` | `new_context(url="")` | 创建页面 Context |
| `Runtime` | `close()` / `with` | 关闭运行时 |
| `Context` | `eval(source, name="", to_py=False)` | 执行 JS 并返回 Python 值 |
| `Context` | `expose(obj, name=None, **kwargs)` | 向 `__lengjing__.data` 注入数据/函数 |
| `Context` | `advance(ms=0)` / `sleep(ms=0)` / `tick(ms=0)` | 驱动事件循环 |
| `Context` | `drain()` / `drain_microtasks()` | 执行到期任务 / 微任务 |
| `Context` | `navigate(url, headers=None)` | 真实网络加载页面（`real_network=True`） |
| `Fingerprint` | `chrome156_win64()` / `merge()` / `to_dict()` / `validate()` | 指纹配置 |

完整参考：[docs/python-api.md](docs/python-api.md)。

### JavaScript 工具对象

```javascript
__lengjing__.data                 // Python expose 注入的数据/函数
__lengjing__.page.load(snapshot)  // 加载 HTML、资源并执行页面脚本
__lengjing__.netLog.entries       // XHR/fetch 请求记录
__lengjing__.eventLoop.advance(ms)
__lengjing__.input.dispatchPointerEvent(event)
__lengjing__.input.dispatchMouseEvent(event)
__lengjing__.wrapNative(fn, "name")
```

完整参考：[docs/javascript-api.md](docs/javascript-api.md)。

---

## 文档导航

| 开始使用 | 深入使用 | 参考与维护 |
|---|---|---|
| [安装与快速上手](docs/getting-started.md) | [JavaScript API](docs/javascript-api.md) | [Python API](docs/python-api.md) |
| [案例索引](examples/README.md) | [网络能力](docs/network.md) | [架构设计](docs/architecture.md) |
| [常见问题](docs/troubleshooting.md) | [环境与指纹](docs/environment.md) | [路线图与边界](docs/roadmap.md) |

- 文档中心：[docs/index.md](docs/index.md)
- 更新记录：[CHANGELOG.md](CHANGELOG.md)
- 贡献指南：[CONTRIBUTING.md](CONTRIBUTING.md)

---

## 更新记录

### 0.1.0

- 原生 V8 运行时与 CPython 扩展
- 页面级 Context、DOM/BOM、事件循环、Cookie/Storage/IndexedDB
- Chromium `//net` 真实网络、fetch/XHR、Abort、Cookie、navigate
- 动态 `<script>` 自动加载、嵌套脚本队列、`load/error` 与 `currentScript`
- 挂起网络请求的线程安全清理
- WebCrypto、Canvas/WebGL/Audio 模型、指纹 Profile、兼容层
- 10 个端到端案例与 M0–M4 回归测试

完整记录：[CHANGELOG.md](CHANGELOG.md)

---

## 贡献与声明

欢迎提交文档改进、通用能力补丁和脱敏案例。参与前请阅读 [CONTRIBUTING.md](CONTRIBUTING.md)。

> **免责声明**：本项目仅用于合法授权的安全研究、互操作性和学习用途。请勿用于未经授权的访问、攻击或绕过访问控制。使用者应自行承担合规责任。
