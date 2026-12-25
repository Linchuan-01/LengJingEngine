# lengjing-engine — Python 原生的 V8 浏览器运行时

[![GitHub](https://img.shields.io/badge/GitHub-Linchuan--01%2FLengJingEngine-blue?logo=github)](https://github.com/Linchuan-01/LengJingEngine)
[![Platform](https://img.shields.io/badge/platform-Windows%20x64-blue)]()
[![Python](https://img.shields.io/badge/python-3.10%20%7C%203.13-blue)]()

**lengjing-engine（棱镜引擎）** 是一个嵌入 CPython 的 Chromium V8 浏览器运行时，用于直接运行和分析依赖浏览器环境的 JavaScript。

它不启动 Chrome，也不是 JS 模拟器：每个页面都在真实的 V8 Isolate 中运行，拥有独立的 DOM/BOM、事件循环、Cookie/Storage、WebCrypto、Canvas/WebGL/Audio 环境，并可按需启用 Chromium `//net` 真实网络。

适合以下场景：

- 分析、调试和复现前端 JS 加密/签名/风控脚本
- 执行依赖 DOM/BOM/WebCrypto/Canvas/WebGL 的混淆或虚拟机代码
- 在 Python 中构造可控的浏览器指纹与页面环境
- 让站点安全脚本在页面上下文中自动发起请求、获取行为标记并生成 token
- 作为 Python 项目的嵌入式 JS 浏览器运行时

> 仅用于合法授权的安全研究、互操作性和学习用途。请遵守目标网站服务条款及所在地法律法规，勿用于未授权访问或攻击。

---

## 核心亮点

| 特性 | 说明 |
|---|---|
| **原生 V8** | 直接嵌入 Chromium V8 Isolate，支持 ES6+ / Promise / async / class / 混淆 JSVMP |
| **页面级隔离** | 每个 `Context` 拥有独立全局对象、DOM、Cookie、Storage、事件循环和网络状态 |
| **浏览器环境** | BOM、DOM lite、事件系统、CSSStyleDeclaration、iframe `contentWindow`、可信输入 |
| **页面加载** | `page.load(snapshot)` 离线解析 HTML、执行脚本与资源；`ctx.navigate()` 真实网络加载 |
| **真实网络** | `real_network=True` 时通过 Chromium `//net` 发起 fetch/XHR，处理 Cookie/重定向/Abort |
| **动态脚本** | 自动加载 `appendChild` / `insertBefore` 插入的 `<script>`，支持嵌套加载与 `load/error` |
| **指纹配置** | 内置 Chrome 156 Windows x64 默认 Profile，支持深合并覆盖和一致性校验 |
| **加密与图形** | SubtleCrypto、Canvas 2D、WebGL/WebGL2 参数模型、OfflineAudioContext |
| **存储** | 内存 Cookie Jar、localStorage、sessionStorage、IndexedDB |
| **可观测性** | `netLog` 请求记录、DOM 跟踪、`JSError` 调用栈、手动事件循环推进 |
| **案例齐全** | 抖音 abogus、京东 h5st、京东联盟、BOSS、药监局、海关瑞数、税务、TDC 等示例 |

---

## 安装

```bash
pip install lengjing-engine
```

导入模块名为 **`LengJingEngine`**（不带下划线）：

```python
import LengJingEngine

print(LengJingEngine.__version__)
```

当前已验证环境：

- Windows x64
- CPython 3.10 / 3.13（请安装与当前 Python 版本匹配的预编译 wheel）

发布后直接通过 `pip install lengjing-engine` 安装即可；无需手动编译或配置 Chromium。

---

## 快速开始

### 1. 执行 JavaScript

```python
import LengJingEngine

with LengJingEngine.Runtime() as runtime:
    ctx = runtime.new_context(url="https://example.com/")

    print(ctx.eval("1 + 2"))                      # 3
    print(ctx.eval("'hello' + ' world'"))         # "hello world"
    print(ctx.eval("[1, 2, 3].map(x => x * 2)"))  # [2, 4, 6]
    print(ctx.eval("navigator.userAgent"))
    print(ctx.eval("navigator.webdriver"))        # False

    ctx.close()
```

### 2. 操作 DOM

```python
import LengJingEngine

with LengJingEngine.Runtime() as runtime:
    ctx = runtime.new_context(url="https://example.com/")
    ctx.eval("""
        document.documentElement.innerHTML = `
          <html>
            <body>
              <div id="app" class="box">Hello</div>
            </body>
          </html>
        `;
    """)
    print(ctx.eval("document.getElementById('app').textContent"))  # Hello
    print(ctx.eval("document.querySelector('.box').className"))      # box
    ctx.close()
```

### 3. 加载页面与执行外部脚本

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
                "https://example.com/app.js": (
                    "window.APP_LOADED = true;"
                    "window.calc = function(x) { return x * 10; };"
                ),
            },
        },
        "snapshot",
    )
    ctx.eval("__lengjing__.page.load(__lengjing__.data.snapshot)")
    print(ctx.eval("window.APP_LOADED"))  # True
    print(ctx.eval("window.calc(6)"))     # 60
    ctx.close()
```

### 4. 使用真实网络

```python
import time
import LengJingEngine

with LengJingEngine.Runtime(
    config={"real_network": True}
) as runtime:
    ctx = runtime.new_context(url="https://example.com/")
    ctx.eval("""
        window.__data = "";
        fetch("https://example.com/api/data")
          .then(r => r.text())
          .then(t => { window.__data = t; })
          .catch(e => { window.__data = "ERR:" + e; });
    """)

    # 真实网络在独立线程完成；推进事件循环并给网络线程留出时间
    for _ in range(100):
        ctx.advance(20)
        time.sleep(0.01)
        if ctx.eval("window.__data !== ''"):
            break

    print(ctx.eval("window.__data"))
    ctx.close()
```

> 使用 `real_network=True` 时，异步网络请求的完成依赖真实网络线程，推荐在循环中同时 `ctx.advance(ms)` 和 `time.sleep(...)`；逻辑时间 `ctx.advance` 只推进 JS 虚拟时钟，不会等待真实网络耗时。

---

## 典型使用流程

### 场景一：离线执行目标 JS，计算签名

适合已有 HTML/JS 内容、只需要执行某段加密代码的场景。

```python
import requests
import LengJingEngine

PAGE_URL = "https://example.com/page"
SCRIPT_URL = "https://example.com/static/sign.js"

session = requests.Session()
html = session.get(PAGE_URL).text
script = session.get(SCRIPT_URL).text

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

with LengJingEngine.Runtime(
    fingerprint=environment,
    config={"timezone": "Asia/Shanghai"},
    tool_namespace="__lengjing__",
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

    # 调用页面脚本暴露的签名函数
    signature = ctx.eval("window.sign('payload', Date.now())")
    print(signature)
    ctx.close()
```

### 场景二：JS 发起 XHR/fetch 时，Python 侧查看请求

默认记录器模式（`real_network=False`）不会发出真实网络请求，只记录请求，适合先分析签名参数：

```python
import json
import LengJingEngine

with LengJingEngine.Runtime() as runtime:
    ctx = runtime.new_context(url="https://example.com/")
    ctx.eval("""
        var xhr = new XMLHttpRequest();
        xhr.open("POST", "https://api.example.com/query", false);
        xhr.setRequestHeader("Content-Type", "application/json");
        xhr.send(JSON.stringify({a: 1}));
    """)

    entries = ctx.eval("__lengjing__.netLog.entries")
    for entry in entries:
        print(json.dumps(entry, ensure_ascii=False, indent=2))
    ctx.close()
```

之后由 Python 使用 `requests` / `curl_cffi` 等工具发送请求，完全控制代理、TLS 和 Cookie。

### 场景三：让站点安全脚本自动完成真实请求链

对于依赖 `request_algo`、`behavior_report`、动态脚本加载的站点（如京东/京东联盟），推荐启用 `real_network=True`，让页面脚本自己完成完整流程：

```python
import time
import requests
import LengJingEngine

UA = (
    "Mozilla/5.0 (Windows NT 10.0; Win64; x64) "
    "AppleWebKit/537.36 (KHTML, like Gecko) Chrome/156.0.0.0 Safari/537.36"
)
SECURITY_URL = "https://storage.360buyimg.com/webcontainer/js_security_v3_0.1.5.js"

with LengJingEngine.Runtime(
    fingerprint={
        "navigator": {"userAgent": UA, "language": "zh-CN", "languages": ["zh-CN"]},
        "location": {
            "href": "https://union.jd.com/proManager/index",
            "origin": "https://union.jd.com",
        },
    },
    config={"real_network": True, "timezone": "Asia/Shanghai"},
) as runtime:
    ctx = runtime.new_context(url="https://union.jd.com/proManager/index")

    # 注入页面安全脚本；其内部动态加载的 rac.js 会由 lengjing-engine 自动获取执行
    ctx.eval(requests.get(SECURITY_URL, timeout=30).text, name=SECURITY_URL)

    def pump(rounds=120):
        for _ in range(rounds):
            ctx.advance(20)
            time.sleep(0.01)

    # 等待行为标记完成
    for _ in range(120):
        ctx.advance(20)
        time.sleep(0.01)
        if ctx.eval("""
            !!(window.__JDWEBSIGNHELPER_$DATA__ &&
               window.__JDWEBSIGNHELPER_$DATA__['main.sign#__data'] &&
               window.__JDWEBSIGNHELPER_$DATA__['main.sign#__data'].labels &&
               window.__JDWEBSIGNHELPER_$DATA__['main.sign#__data'].labels.length)
        """):
            break

    ctx.eval("window.__signer = new window.ParamsSign({appId: '586ae'});")
    # page.load / 真实网络自动运行后，可在这里继续调用页面签名方法并读取结果
    print(ctx.eval("__lengjing__.netLog.entries.length"))
    ctx.close()
```

完整案例见 [examples/lengjing_engine_union_h5st.py](examples/lengjing_engine_union_h5st.py) 和 [examples/lengjing_engine_h5st.py](examples/lengjing_engine_h5st.py)。

### 场景四：加载真实 URL 页面

```python
import LengJingEngine

with LengJingEngine.Runtime(config={"real_network": True}) as runtime:
    ctx = runtime.new_context()
    result = ctx.navigate(
        "https://example.com/",
        headers={"Accept": "text/html"},
    )
    print(result)                              # {"status": 200, "url": "..."}
    print(ctx.eval("document.title"))
    print(ctx.eval("document.body.innerText"))
    ctx.close()
```

`ctx.navigate` 会通过 `//net` 获取 HTML、执行页面脚本并同步 `location`。它当前是阻塞式 Python 调用。

---

## Python API 速查

### `LengJingEngine.Runtime`

```python
LengJingEngine.Runtime(
    fingerprint=None,
    config=None,
    tool_namespace="__lengjing__",
    time_mode="",
)
```

| 参数 | 说明 |
|---|---|
| `fingerprint` | 覆盖默认指纹的 `dict` 或 `LengJingEngine.Fingerprint` |
| `config` | `real_network`、`proxy`、`timezone`、`locale`、`time.mode`/`time_mode` |
| `tool_namespace` | JS 工具对象名称，默认 `__lengjing__` |
| `time_mode` | `"logical"`（默认）或 `"system"` |

| 方法/属性 | 说明 |
|---|---|
| `new_context(url="")` | 创建页面上下文 |
| `close()` | 关闭 Runtime |
| `fingerprint` | 当前 Profile 的 `Fingerprint` 副本 |
| `with` 语句 | 退出时自动关闭 |

### `LengJingEngine.Context`

| 方法/属性 | 说明 |
|---|---|
| `eval(source, name="", to_py=False)` | 执行 JS 并返回转换后的 Python 值 |
| `expose(obj, name=None, **kwargs)` | 将 Python 数据/函数暴露到 `<tool_namespace>.data` |
| `advance(ms=0)` | 推进事件循环时钟并执行到期任务 |
| `sleep(ms=0)` | 逻辑模式下推进虚拟时间；系统模式下真实等待 |
| `tick(ms=0)` / `drain()` / `drain_microtasks()` | 事件循环分步控制 |
| `navigate(url, headers=None)` | 通过 `//net` 加载页面（需 `real_network=True`） |
| `close()` | 关闭页面 |
| `loop` | 事件循环门面 |

### `LengJingEngine.Fingerprint`

```python
fp = LengJingEngine.Fingerprint.chrome156_win64()
fp = fp.merge({"navigator": {"languages": ["zh-CN", "zh"]}})
print(fp.to_dict())
print(fp.validate())
```

### 异常

- `LengJingEngine.JSError`：JS 执行错误、`navigate` 失败等
- `TypeError`：参数类型错误
- `RuntimeError`：Context/Runtime 已关闭或生命周期错误

完整 Python API 文档：[docs/python-api.md](docs/python-api.md)。

---

## JavaScript 工具对象 `__lengjing__`

页面内默认注入 `window.__lengjing__`，常用入口：

| 入口 | 说明 |
|---|---|
| `__lengjing__.data` | Python `ctx.expose()` 注入的数据与函数 |
| `__lengjing__.netLog.entries` | 所有 XHR/fetch 请求记录 |
| `__lengjing__.page.load(snapshot)` | 加载 HTML 快照、资源并执行脚本 |
| `__lengjing__.page.navigation()` | 查看脚本触发的导航请求 |
| `__lengjing__.eventLoop` | `advance` / `sleep` / `tick` / `drain` / `drainMicrotasks` |
| `__lengjing__.input` | `dispatchMouseEvent` / `dispatchPointerEvent` 可信输入 |
| `__lengjing__.wrapNative(fn, name)` | 将 JS 函数伪装成原生函数外观 |
| `__lengjing__.cookieHeader()` | 当前 URL 对应的 Cookie 请求头 |

`page.load` 的 `snapshot` 字段：

```js
__lengjing__.page.load({
  baseURL: "https://example.com/",
  html: "<html><body>...</body></html>",
  headers: [["Content-Type", "text/html"]],
  resources: {
    "https://example.com/app.js": "window.loaded = true;",
  }
});
```

完整 JS API 文档：[docs/javascript-api.md](docs/javascript-api.md)。

---

## 功能详解

### 1. 指纹与环境配置

```python
import LengJingEngine

with LengJingEngine.Runtime(
    fingerprint={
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
        "canvas": {
            "toDataURL": {"png": "data:image/png;base64,..."},
        },
        "timezone": "Asia/Shanghai",
        "locale": "zh-CN",
    },
    config={"timezone": "Asia/Shanghai"},
) as runtime:
    ctx = runtime.new_context(url="https://example.com/")
    print(ctx.eval("navigator.userAgent"))
    print(ctx.eval("screen.width"))
    print(ctx.eval("Intl.DateTimeFormat().resolvedOptions().timeZone"))
    ctx.close()
```

查看全部默认字段：

```python
import json
import LengJingEngine

print(json.dumps(
    LengJingEngine.Fingerprint.chrome156_win64().to_dict(),
    ensure_ascii=False,
    indent=2,
))
```

> 时区和 locale 在同一进程内是全局设置，切换不同时区请使用多进程。

### 2. Python ↔ JavaScript 互操作

```python
import LengJingEngine

with LengJingEngine.Runtime() as runtime:
    ctx = runtime.new_context()

    # Python 数据 -> JS
    ctx.expose(42, "answer")
    ctx.expose({"html": "<html>...</html>"}, "snapshot")
    ctx.expose(lambda msg: print("JS says:", msg), "log")

    print(ctx.eval("__lengjing__.data.answer"))           # 42
    print(ctx.eval("__lengjing__.data.snapshot.html"))
    ctx.eval("__lengjing__.data.log('hello from JS')")
    ctx.close()
```

### 3. 事件循环与定时器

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
| `ctx.advance(ms)` | 推进逻辑时钟并执行到期任务 |
| `ctx.sleep(ms)` | 逻辑模式推进虚拟时间；系统模式真实等待 |
| `ctx.drain()` | 执行当前到期任务，不额外等待 |
| `ctx.drain_microtasks()` | 只执行 Promise/微任务 |
| `ctx.loop.advance(ms)` | 同 `ctx.advance` |

### 4. 网络：离线记录模式 vs 真实网络

| 模式 | 配置 | 行为 |
|---|---|---|
| 记录器 | `real_network=False`（默认） | 不连接真实网络；请求写入 `netLog`，返回空响应 |
| 真实网络 | `real_network=True` | 通过 Chromium `//net` 发起请求，完成回调进入事件循环 |

真实网络示例：

```python
import time
import LengJingEngine

with LengJingEngine.Runtime(config={"real_network": True}) as runtime:
    ctx = runtime.new_context(url="https://example.com/")
    ctx.eval("""
        window.__status = 0;
        var xhr = new XMLHttpRequest();
        xhr.open("GET", "https://example.com/api", true);
        xhr.onload = function() {
          window.__status = xhr.status;
          window.__text = xhr.responseText;
        };
        xhr.onerror = function() { window.__status = -1; };
        xhr.send();
    """)
    for _ in range(100):
        ctx.advance(20)
        time.sleep(0.01)
        if ctx.eval("window.__status !== 0"):
            break
    print(ctx.eval("window.__status"), ctx.eval("window.__text"))
    ctx.close()
```

Cookie 示例：

```python
with LengJingEngine.Runtime() as runtime:
    ctx = runtime.new_context(url="https://example.com/")
    ctx.eval("document.cookie = 'token=abc; path=/';")
    print(ctx.eval("document.cookie"))
    ctx.close()
```

真实网络、Cookie、动态脚本、生命周期细节：[docs/network.md](docs/network.md)。

### 5. 动态脚本与自动链路

`real_network=True` 下，通过 DOM 插入 `<script>` 会自动加载并执行：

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

嵌套动态脚本会在当前脚本执行完成后继续执行，适用于 `security.js -> rac.js` 这类链式加载。

### 6. 加密与图形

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
    print(ctx.eval("""
        var c = document.createElement("canvas");
        var ctx2d = c.getContext("2d");
        ctx2d.fillRect(0, 0, 10, 10);
        c.toDataURL("image/png").slice(0, 22)
    """))
    ctx.close()
```

WebCrypto、Canvas/WebGL/Audio、IndexedDB、兼容层说明：[docs/environment.md](docs/environment.md)。

### 7. 可信输入（滑块/点击）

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
          type: "mouseup",
          target: document.body,
          clientX: 200,
          clientY: 300,
          button: 0,
          buttons: 0
        });
    """)
    ctx.close()
```

可信输入的 `isTrusted` 为 `true`；脚本通过 `dispatchEvent` 派发的事件为 `false`。

---

## 案例一览

完整列表与类说明见 [examples/README.md](examples/README.md)。

```bash
python examples/lengjing_engine_abogus.py
python examples/lengjing_engine_h5st.py
python examples/lengjing_engine_union_h5st.py
python examples/lengjing_engine_zp_stoken.py
```

| 文件 | 说明 |
|---|---|
| `examples/lengjing_engine_abogus.py` | 抖音 a_bogus / bdms |
| `examples/lengjing_engine_h5st.py` | 京东主站 h5st（线上安全脚本流程） |
| `examples/lengjing_engine_union_h5st.py` | 京东联盟 unionSearchRecommend（真实网络自动链路） |
| `examples/lengjing_engine_zp_stoken.py` | BOSS `__zp_stoken__` |
| `examples/lengjing_engine_customs.py` | 海关瑞数完整链路 |
| `examples/lengjing_engine_nmpa.py` | 药监局签名与页面加载 |
| `examples/lengjing_engine_tax.py` | 税务瑞数验证码 |
| `examples/lengjing_engine_tdc.py` | 腾讯 TDC |
| `examples/lengjing_engine_ouyeel.py` | 欧冶瑞数 |
| `examples/LengJingEngineRuishu.py` | 瑞数双 Cookie 求解辅助类 |

> 站点脚本和风控策略会变化，案例状态以实时运行结果为准。

---

## 最佳实践

### 使用 `page.load` 而不是只 `eval` 孤立代码

依赖页面 DOM、`document.currentScript`、脚本顺序或事件生命周期的安全脚本，应使用 `page.load` / `navigate`，并传入真实 URL 与资源。直接 `ctx.eval` 适合验证独立函数或表达式。

### 真实网络要推进事件循环并等待网络线程

```python
for _ in range(100):
    ctx.advance(20)
    time.sleep(0.01)
    if done:
        break
```

只调用 `ctx.advance(20)` 而不让出真实时间，可能导致网络线程尚未返回。

### 离线分析与在线请求分离

- 默认 `real_network=False`：捕获请求参数到 `netLog`，由 Python 自行发送真实请求；
- 需要脚本自行完成 `request_algo` / `behavior_report` 等链路时，使用 `real_network=True`。

### 需要页面自动加载的脚本让网络能力处理

`real_network=True` 会真实拉取动态 `<script>` 并执行；离线模式需要在 `resources` 中提供脚本内容。

### 指纹保持内部一致

UA、`userAgentData`、平台、屏幕、WebGL 参数应来自同一画像。修改 UA 时注意派生字段与语言/时区一致。

### 不同指纹使用多进程

同一进程内 V8/ICU 时区、locale 是进程级设置。需要多个独立环境时建议使用多个 Runtime；需要不同时区时使用多进程。

### 调试建议

```python
try:
    ctx.eval(source, name="https://example.com/app.js")
except LengJingEngine.JSError as exc:
    print(exc)
```

```powershell
$env:LENGJING_ENGINE_TRACE_DOM = "1"
```

更多排查方法见 [docs/troubleshooting.md](docs/troubleshooting.md)。

---

## 当前边界

- DOM 为轻量实现，无完整 HTML5 解析、CSS 布局与盒模型；
- Canvas/WebGL/Audio 为确定性模型，不是实际 GPU/DSP 渲染；
- WebCrypto 尚未完整支持 RSA/ECDSA/Ed25519/JWK；
- 真实网络以 HTTP/1.1 为主，WebSocket/HTTP2/CORS/Streams 尚在规划；
- Worker 为轻量模拟；
- 站点接口和风控会变化，案例需按线上脚本更新。

详见 [docs/roadmap.md](docs/roadmap.md) 和 [docs/environment.md](docs/environment.md)。

---

## 文档

| 文档 | 内容 |
|---|---|
| [docs/index.md](docs/index.md) | 文档地图 |
| [docs/getting-started.md](docs/getting-started.md) | 安装与快速使用 |
| [docs/python-api.md](docs/python-api.md) | Python API 参考 |
| [docs/javascript-api.md](docs/javascript-api.md) | JS 环境与 `__lengjing__` 工具 |
| [docs/network.md](docs/network.md) | 网络、Cookie、动态脚本与生命周期 |
| [docs/environment.md](docs/environment.md) | 指纹、DOM/BOM、兼容层、Crypto/Canvas |
| [docs/architecture.md](docs/architecture.md) | 架构与模块设计 |
| [docs/troubleshooting.md](docs/troubleshooting.md) | 常见问题排查 |
| [docs/roadmap.md](docs/roadmap.md) | 路线图与边界 |
| [examples/README.md](examples/README.md) | 案例详细说明 |

## 更新记录与贡献

- [CHANGELOG.md](CHANGELOG.md)
- [CONTRIBUTING.md](CONTRIBUTING.md)

## 免责声明

本项目仅用于合法授权的安全研究、互操作性和学习用途。使用者应自行遵守目标网站服务条款及所在地法律法规。作者不对任何未授权或滥用行为承担责任。
