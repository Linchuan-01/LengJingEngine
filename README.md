<div align="center">
  <img src="assets/logo.svg" width="108" alt="lengjing-engine logo">
  <h1>lengjing-engine</h1>
  <p><strong>Python 原生的 V8 浏览器运行时 · 棱镜引擎</strong></p>
  <p>在真实 V8 Isolate 中加载页面、执行前端加密与风控脚本，并提供可控的 DOM/BOM、<br>指纹配置、事件循环和 Chromium <code>//net</code> 真实网络能力。</p>
  <p>
    <img src="https://img.shields.io/badge/version-0.1.0-4f46e5?style=flat-square" alt="version">
    <img src="https://img.shields.io/badge/python-3.10%20%7C%203.13-2563eb?style=flat-square" alt="python">
    <img src="https://img.shields.io/badge/platform-Windows%20x64-0f766e?style=flat-square" alt="platform">
    <img src="https://img.shields.io/badge/import-LengJingEngine-7c3aed?style=flat-square" alt="import">
  </p>
  <p>
    <a href="#快速开始">快速开始</a> ·
    <a href="#核心用法">核心用法</a> ·
    <a href="#模块案例">模块案例</a> ·
    <a href="#架构概览">架构</a> ·
    <a href="docs/index.md">文档</a> ·
    <a href="docs/python-api.md">Python API</a> ·
    <a href="docs/javascript-api.md">JavaScript API</a>
  </p>
</div>

---

## 简介

**lengjing-engine（棱镜引擎）** 是一个嵌入 CPython 的 Chromium V8 浏览器运行时，用于执行、分析和复现依赖浏览器环境的 JavaScript。

它不是无头浏览器驱动，也不是 JS 模拟器。每个页面都在独立的 V8 Isolate 中运行，自带 DOM、BOM、事件循环、Cookie/Storage、Canvas/WebGL/Audio 环境和可选的真实网络栈。

- **真实 V8 执行**：直接运行现代 JS、Promise、async、WebCrypto、混淆脚本与 JSVMP。
- **页面级环境**：一个 `Context` 对应一个页面，状态隔离、可控、可重复。
- **真实网络可选**：默认离线记录请求；开启 `real_network=True` 后由 `//net` 发出请求。
- **面向逆向工程**：`netLog`、可信输入、指纹 Profile、`wrapNative` 和兼容层帮助定位与复现站点逻辑。

> 仅用于合法授权的安全研究、互操作性和学习用途。请遵守目标网站服务条款及所在地法律法规。

---

## 目录

- [安装](#安装)
- [快速开始](#快速开始)
- [核心用法](#核心用法)
  - [执行 JS 与 DOM](#1-执行-js-与-dom)
  - [加载页面脚本](#2-加载页面脚本)
  - [真实网络请求](#3-真实网络请求)
  - [指纹与环境配置](#4-指纹与环境配置)
  - [Python 与 JavaScript 互操作](#5-python-与-javascript-互操作)
  - [事件循环与异步等待](#6-事件循环与异步等待)
- [架构概览](#架构概览)
- [模块案例](#模块案例)
- [API 速览](#api-速览)
- [文档导航](#文档导航)
- [项目状态](#项目状态)
- [贡献与声明](#贡献与声明)

---

## 安装

```bash
pip install lengjing-engine
```

```python
import LengJingEngine

print(LengJingEngine.__version__)
```

| 项目 | 要求 |
|---|---|
| 操作系统 | Windows x64 |
| Python | CPython 3.10 / 3.13（请安装匹配当前 Python 版本的 wheel） |
| 导入名 | `LengJingEngine` |
| 发行名 | `lengjing-engine` |

---

## 快速开始

```python
import LengJingEngine

with LengJingEngine.Runtime() as runtime:
    ctx = runtime.new_context(url="https://example.com/")

    # 原生 JS
    print(ctx.eval("1 + 2"))                       # 3
    print(ctx.eval("[1, 2, 3].map(x => x * 2)"))    # [2, 4, 6]

    # 浏览器环境开箱可用
    print(ctx.eval("navigator.userAgent"))
    print(ctx.eval("navigator.webdriver"))          # False

    # DOM 操作
    ctx.eval("""
        document.documentElement.innerHTML = `
          <html><body>
            <div id="app" class="card">Hello</div>
          </body></html>
        `;
    """)
    print(ctx.eval("document.querySelector('.card').textContent"))  # Hello
    ctx.close()
```

### 加载页面脚本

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

### 真实网络请求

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

    # 推进事件循环，并给真实网络线程留出完成时间
    for _ in range(100):
        ctx.advance(20)
        time.sleep(0.01)
        if ctx.eval("window.__result !== ''"):
            break

    print(ctx.eval("window.__result"))
    ctx.close()
```

> 默认 `real_network=False` 时请求只记录到 `netLog`，由 Python 自行发送；`real_network=True` 才会真实连接网络。

---

## 核心用法

### 1. 执行 JS 与 DOM

```python
import LengJingEngine

with LengJingEngine.Runtime() as runtime:
    ctx = runtime.new_context(url="https://example.com/")

    # 返回值自动转换为 Python 类型
    result = ctx.eval("({name: 'test', items: [1, 2, 3]})")
    print(result["items"])  # [1, 2, 3]

    # DOM / 事件 / 存储 / Crypto 等浏览器 API
    print(ctx.eval("document.title"))
    print(ctx.eval("typeof crypto.subtle.digest"))  # function
    print(ctx.eval("typeof localStorage.setItem"))  # function
    print(ctx.eval("typeof XMLHttpRequest"))        # function
    ctx.close()
```

### 2. 加载页面脚本

`__lengjing__.page.load(snapshot)` 解析 HTML、加载资源并执行页面内脚本，适合离线注入 HTML/JS：

```js
__lengjing__.page.load({
  baseURL: "https://example.com/",
  html: "<html><body><script src='/app.js'></script></body></html>",
  headers: [["Content-Type", "text/html"]],
  resources: {
    "https://example.com/app.js": "window.loaded = true;"
  }
});
```

- `resources` 支持字符串或 `{body: "..."}`。
- `real_network=True` 时，未出现在 `resources` 的外部脚本会尝试通过 `//net` 获取。
- 动态 `appendChild` / `insertBefore` 插入的 `<script>` 同样会自动加载和执行，支持嵌套脚本队列。

完整说明：[docs/javascript-api.md](docs/javascript-api.md)、[docs/network.md](docs/network.md)。

### 3. 真实网络请求

```python
import LengJingEngine

with LengJingEngine.Runtime(config={
    "real_network": True,
    "proxy": "http://127.0.0.1:7890",  # 可选
}) as runtime:
    ctx = runtime.new_context()

    # 直接加载页面（阻塞式）
    result = ctx.navigate("https://example.com/")
    print(result)  # {'status': 200, 'url': '...'}

    # Cookie 自动写入 Context Cookie Jar
    print(ctx.eval("document.cookie"))
    ctx.close()
```

真实网络支持 fetch / XHR、Cookie、重定向、`AbortController`、`XHR.abort()`。关闭 Context/Runtime 会安全取消在途请求并清理回调，无需手动 sleep 等待。

完整说明：[docs/network.md](docs/network.md)。

### 4. 指纹与环境配置

```python
import LengJingEngine

fp = LengJingEngine.Fingerprint.chrome156_win64().merge({
    "navigator": {
        "userAgent": (
            "Mozilla/5.0 (Windows NT 10.0; Win64; x64) "
            "AppleWebKit/537.36 (KHTML, like Gecko) Chrome/156.0.0.0 Safari/537.36"
        ),
        "language": "zh-CN",
        "languages": ["zh-CN", "en-US"],
        "platform": "Win32",
        "hardwareConcurrency": 8,
    },
    "screen": {"width": 1920, "height": 1080},
    "webgl": {
        "UNMASKED_VENDOR_WEBGL": "Google Inc. (NVIDIA)",
    },
    "timezone": "Asia/Shanghai",
    "locale": "zh-CN",
})

with LengJingEngine.Runtime(fingerprint=fp) as runtime:
    ctx = runtime.new_context(url="https://example.com/")
    print(ctx.eval("navigator.languages"))
    print(ctx.eval("screen.width"))
    ctx.close()
```

查看完整默认字段：

```python
import json
import LengJingEngine

print(json.dumps(
    LengJingEngine.Fingerprint.chrome156_win64().to_dict(),
    ensure_ascii=False,
    indent=2,
))
```

完整说明：[docs/environment.md](docs/environment.md)。

### 5. Python 与 JavaScript 互操作

```python
import LengJingEngine

with LengJingEngine.Runtime() as runtime:
    ctx = runtime.new_context()

    ctx.expose(42, "answer")
    ctx.expose({"html": "<html></html>"}, "snapshot")
    ctx.expose(lambda msg: print("JS:", msg), "log")

    print(ctx.eval("__lengjing__.data.answer"))             # 42
    print(ctx.eval("__lengjing__.data.snapshot.html"))
    ctx.eval("__lengjing__.data.log('hello from JS')")
    ctx.close()
```

### 6. 事件循环与异步等待

```python
import LengJingEngine

with LengJingEngine.Runtime(time_mode="logical") as runtime:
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
| `ctx.advance(ms)` | 推进时钟并执行到期任务 |
| `ctx.sleep(ms)` | 逻辑模式推进虚拟时间；系统模式真实等待 |
| `ctx.drain()` | 执行当前到期任务 |
| `ctx.drain_microtasks()` | 仅执行 Promise/微任务 |
| `__lengjing__.eventLoop.advance(ms)` | JS 侧驱动事件循环 |

> 真实网络异步完成同时依赖真实网络线程时间，循环中建议 `ctx.advance(20)` + `time.sleep(0.01)`。

---

## 架构概览

<p align="center">
  <img src="assets/architecture.svg" alt="lengjing-engine architecture" width="100%">
</p>

lengjing-engine 将 Python 侧的 `Runtime` / `Context` 通过 C++ Bridge 连接到真实 V8 Isolate：

- **Runtime**：V8 Isolate、默认 Profile、可选 `NetService`。
- **Context**：独立页面环境、DOM/BOM、事件循环、Cookie/Storage、补丁和资源。
- **NetService**：Chromium `//net` 网络线程与 URLRequest 生命周期。
- **工具对象**：默认 `__lengjing__`，提供 `page`、`netLog`、`eventLoop`、`input` 等观测/控制入口。

详细设计见 [docs/architecture.md](docs/architecture.md)。

---

## 模块案例

所有案例位于 [`examples/`](examples/README.md)，采用统一的类封装与 `run()` 入口，默认打印完整端到端响应。

```bash
pip install lengjing-engine requests curl_cffi

python examples/lengjing_engine_abogus.py
python examples/lengjing_engine_h5st.py
python examples/lengjing_engine_union_h5st.py
python examples/lengjing_engine_zp_stoken.py
```

| 文件 | 类 | 内容 |
|---|---|---|
| `lengjing_engine_abogus.py` | `AbogusExample` | 抖音 `a_bogus` / bdms |
| `lengjing_engine_h5st.py` | `JdH5stExample` | 京东主站 h5st（线上 `0.1.4` + `ParamsSign`） |
| `lengjing_engine_union_h5st.py` | `UnionH5stExample` | 京东联盟 `unionSearchRecommend` 真实网络自动链路 |
| `lengjing_engine_zp_stoken.py` | `BossZpStokenExample` | BOSS `__zp_stoken__` + 职位接口 |
| `lengjing_engine_nmpa.py` | `NmpaSearchExample` | 药监局签名与页面加载 |
| `lengjing_engine_customs.py` | `CustomsExample` | 海关瑞数完整链路 |
| `lengjing_engine_tax.py` | `TaxExample` | 税务瑞数验证码 |
| `lengjing_engine_tdc.py` | `TdcExample` | 腾讯 TDC 滑块验证码 |
| `lengjing_engine_ouyeel.py` | `OuyeelExample` | 欧冶瑞数查询 |
| `LengJingEngineRuishu.py` | `RuishuSolver` | 瑞数双 Cookie 求解辅助类 |

站点脚本、接口参数和风控策略会变化，案例结果以实时运行情况为准。依赖和输出说明见 [examples/README.md](examples/README.md)。

---

## API 速览

### Python

```python
import LengJingEngine

runtime = LengJingEngine.Runtime(
    fingerprint=None,
    config={"real_network": False, "proxy": "", "timezone": "Asia/Shanghai"},
    tool_namespace="__lengjing__",
    time_mode="",
)

ctx = runtime.new_context(url="https://example.com/")
ctx.eval(source, name="", to_py=False)
ctx.expose(obj, "name")
ctx.advance(ms=0)
ctx.navigate(url, headers=None)
ctx.close()
runtime.close()
```

| 对象 | 常用接口 |
|---|---|
| `LengJingEngine.Runtime` | `new_context(url="")`、`close()`、`fingerprint`、上下文管理器 |
| `LengJingEngine.Context` | `eval`、`expose`、`advance`、`sleep`、`tick`、`drain`、`drain_microtasks`、`navigate`、`close` |
| `LengJingEngine.Fingerprint` | `chrome156_win64()`、`merge(dict)`、`to_dict()`、`validate()` |
| 异常 | `LengJingEngine.JSError`、`TypeError`、`RuntimeError` |

完整文档：[docs/python-api.md](docs/python-api.md)。

### JavaScript 工具对象

```js
__lengjing__.data                   // Python expose() 注入的数据与函数
__lengjing__.page.load(snapshot)    // 加载 HTML/资源并执行脚本
__lengjing__.page.navigation()      // 查看脚本触发的导航请求
__lengjing__.netLog.entries         // XHR/fetch 请求记录
__lengjing__.eventLoop              // advance / sleep / drain / drainMicrotasks
__lengjing__.input                  // dispatchMouseEvent / dispatchPointerEvent
__lengjing__.wrapNative(fn, name)   // 原生外观函数包装
__lengjing__.cookieHeader()         // 当前 URL Cookie 请求头
```

完整文档：[docs/javascript-api.md](docs/javascript-api.md)。

---

## 文档导航

| 开始使用 | 深入使用 | 参考与维护 |
|---|---|---|
| [快速上手](docs/getting-started.md) | [真实网络](docs/network.md) | [Python API](docs/python-api.md) |
| [常见问题](docs/troubleshooting.md) | [环境与指纹](docs/environment.md) | [JavaScript API](docs/javascript-api.md) |
| [案例索引](examples/README.md) | [架构设计](docs/architecture.md) | [路线图与边界](docs/roadmap.md) |

- 文档中心：[docs/index.md](docs/index.md)
- 更新记录：[CHANGELOG.md](CHANGELOG.md)
- 贡献指南：[CONTRIBUTING.md](CONTRIBUTING.md)

---

## 项目状态

- **版本**：`0.1.0`
- **已完成**：原生 V8 运行时、页面环境、DOM/BOM、事件循环、WebCrypto/Canvas/WebGL/Audio 模型、真实网络 MVP、动态脚本加载、挂起网络安全清理
- **后续计划**：Worker 独立 isolate、完整 iframe/原型链、HTTP/2/QUIC/WebSocket、真实渲染、多版本 wheel

当前边界：

- DOM 为轻量实现，无完整 HTML5 解析和 CSS 布局；
- Canvas/WebGL/Audio 是确定性模型而非真实 GPU/DSP 渲染；
- WebCrypto 暂未完整实现 RSA/ECDSA/Ed25519 等；
- 真实网络以 HTTP/1.1 为主；
- 站点脚本和风控策略变化会影响案例结果。

详见 [docs/roadmap.md](docs/roadmap.md)。

---

## 贡献与声明

欢迎提交文档改进、通用能力补丁和新的脱敏案例。贡献前请阅读 [CONTRIBUTING.md](CONTRIBUTING.md) 和 [CHANGELOG.md](CHANGELOG.md)。

> **免责声明**：本项目仅用于合法授权的安全研究、互操作性和学习用途。请勿用于未经授权的访问、攻击或绕过访问控制。使用者应自行承担合规责任。
