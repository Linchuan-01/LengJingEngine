# lengjing-engine（棱镜引擎）

**lengjing-engine** 是一个嵌入 CPython 的 Chromium V8 浏览器运行时，用于执行、分析和复现前端 JavaScript 加密、签名与风控脚本。

它不是一个纯 Python 的 JS 解释器，也不是无头浏览器驱动：每个页面都在真实的 V8 Isolate 中运行，拥有独立的 DOM/BOM 环境、事件循环、内存存储和可选的 Chromium `//net` 真实网络栈。

- 发行名：`lengjing-engine`
- Python 导入：`import LengJingEngine`
- 当前版本：`0.1.0`
- 运行平台：Windows x64（当前构建）
- 源码语言：C++ / Python

> 仅用于授权的安全研究、互操作性和学习用途。使用者应遵守目标网站的服务条款及所在地法律法规。

---

## 特性概览

| 能力 | 说明 |
|---|---|
| 原生 V8 | 直接嵌入 Chromium V8 Isolate，完整执行现代 JavaScript |
| 页面运行时 | 每个 `Context` 对应一个页面，拥有独立全局对象与内存状态 |
| DOM / BOM | 轻量 DOM、HTML 解析、选择器、innerHTML、事件系统、可信输入 |
| 真实网络 | `real_network=True` 时通过 Chromium `//net` 发起 fetch/XHR |
| 动态脚本 | 支持 `appendChild` / `insertBefore` 动态 `<script>` 加载、执行和嵌套加载 |
| 安全环境 | `compat_shims` 补齐缺失 Web API、CSSStyleDeclaration、iframe 语义 |
| 指纹配置 | 可合并、覆盖和校验浏览器指纹 Profile |
| 加密与图形 | WebCrypto、Canvas 2D、WebGL 参数模型、OfflineAudioContext |
| 存储与状态 | Cookie Jar、localStorage、sessionStorage、IndexedDB（纯内存） |
| 可观测性 | `netLog`、DOM 跟踪、事件循环手动推进、形状差分探针 |
| 案例驱动 | 示例与真实站点脚本验证，覆盖多个主流风控/签名场景 |

## 当前状态

- **M0–M3：已完成**
  - V8/CPython 扩展基座、Profile、事件循环、BOM、DOM lite、可信输入、XHR 记录器
  - WebCrypto、Canvas/WebGL/Audio 确定性模型、IndexedDB、兼容层
- **M4：MVP 已完成**
  - `fetch` / `XMLHttpRequest` 经由 Chromium `//net` 传输
  - Cookie、重定向、Abort、`page.load`、`ctx.navigate`、动态脚本、挂起网络清理
- **M5 / M6：后续规划**
  - Worker 独立 isolate、完整 iframe/原型链反检测、真实 Skia/GPU 渲染
  - HTTP/2 / QUIC、WebSocket 数据帧、多版本 abi3 wheel 与 CI 发布

更详细的里程碑和边界见 [docs/roadmap.md](docs/roadmap.md) 与 [docs/architecture.md](docs/architecture.md)。

## 环境要求

- Windows 10/11 x64
- 对应版本的 CPython（当前本地构建：3.10 / 3.13）
- 从源码构建额外需要：
  - Chromium 156 源码 checkout
  - depot_tools（`gn`、`autoninja`）
  - Visual Studio / Clang 工具链
  - Python 头文件与 import library

## 安装

### 使用 wheel

当发布到私有源或 PyPI 后：

```powershell
python -m pip install lengjing-engine
```

当前本地构建产物：

```powershell
python -m pip install .\build_out\wheels\lengjing_engine-0.1.0-cp310-cp310-win_amd64.whl
```

验证：

```powershell
python -c "import LengJingEngine; print(LengJingEngine.__version__)"
```

### 从源码构建

完整步骤见 [docs/getting-started.md](docs/getting-started.md) 和 [docs/development.md](docs/development.md)。核心流程：

```powershell
# 在 Chromium src 下创建指向本仓库的目录联接
cmd /c mklink /J "E:\SoftWare\chromium-156.0.8078.47.1\src\lengjing_engine" "E:\SoftWare\LinChuanV8\lengjing-engine"

cd E:\SoftWare\chromium-156.0.8078.47.1\src
gn gen out/Mirage
autoninja -C out/Mirage lengjing_engine
```

构建产物位于 `out/Mirage/`：

- `LengJingEngine.pyd`
- `snapshot_blob.bin`
- `v8_context_snapshot.bin`
- `icudtl.dat`

## 快速开始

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
        "href": "https://example.com/",
        "origin": "https://example.com",
        "protocol": "https:",
        "host": "example.com",
        "hostname": "example.com",
        "port": "",
        "pathname": "/",
        "search": "",
        "hash": "",
    },
}

with LengJingEngine.Runtime(
    fingerprint=environment,
    config={"timezone": "Asia/Shanghai"},
) as runtime:
    ctx = runtime.new_context(url="https://example.com/")
    ctx.eval("document.cookie = 'session=abc; path=/';")
    print(ctx.eval("document.cookie"))
    ctx.close()
```

开启真实网络：

```python
with LengJingEngine.Runtime(
    config={"real_network": True, "proxy": "http://127.0.0.1:7890"},
) as runtime:
    ctx = runtime.new_context(url="https://example.com/")
    ctx.eval("""
        window.__result = "";
        fetch("https://example.com/api/data")
          .then(r => r.text())
          .then(t => { window.__result = t; })
          .catch(err => { window.__result = "ERR:" + err; });
    """)
    for _ in range(50):
        ctx.advance(20)
    print(ctx.eval("window.__result || ''"))
    ctx.close()
```

## 文档导航

完整文档见 [docs/index.md](docs/index.md)。

| 文档 | 内容 |
|---|---|
| [docs/getting-started.md](docs/getting-started.md) | 安装、构建、第一个程序、核心概念 |
| [docs/python-api.md](docs/python-api.md) | `Runtime`、`Context`、`Fingerprint` 完整 API |
| [docs/javascript-api.md](docs/javascript-api.md) | JS 侧运行时、`__lengjing__` 工具对象、DOM/事件 |
| [docs/network.md](docs/network.md) | 真实网络、XHR/fetch、Cookie、动态脚本、生命周期 |
| [docs/environment.md](docs/environment.md) | 指纹、DOM/BOM、加密/图形模型、兼容层 |
| [docs/architecture.md](docs/architecture.md) | 总体架构、模块职责、线程模型、构建集成 |
| [docs/development.md](docs/development.md) | 开发环境、代码生成、调试、测试、打包 |
| [docs/troubleshooting.md](docs/troubleshooting.md) | 常见问题、报错排查、站点差异处理 |
| [docs/roadmap.md](docs/roadmap.md) | 里程碑、已知限制、后续计划 |
| [examples/README.md](examples/README.md) | 案例列表、类结构、运行方式和输出说明 |

## 案例

所有案例位于 `examples/`，统一采用类封装与 `run()` 入口，并附带所需资源。

```powershell
# 使用已安装的 LengJingEngine
python examples\lengjing_engine_h5st.py
python examples\lengjing_engine_union_h5st.py
python examples\lengjing_engine_abogus.py

# 使用开发构建
$env:PYTHONPATH = "E:\SoftWare\chromium-156.0.8078.47.1\src\out\Mirage"
python examples\lengjing_engine_h5st.py
```

案例完整列表、依赖和说明见 [examples/README.md](examples/README.md)。

## 测试

```powershell
# 开发构建（默认 out/Mirage）
python tests\test_m0.py
python tests\test_m1.py
python tests\test_m2.py
python tests\test_m3.py
python tests\test_m4.py

# 指定已安装目录
python tests\test_m4.py "D:\path\to\site-packages"
# 或设置 LENGJING_ENGINE_OUT
$env:LENGJING_ENGINE_OUT = "D:\path\to\site-packages"
```

- `test_m0`：基础转换、指纹、Cookie/Storage、错误、多上下文、线程并行
- `test_m1`：事件循环、微任务、逻辑时钟、expose、wrapNative、MessageChannel、时区
- `test_m2`：DOM、选择器、page.load、事件、可信输入、XHR 记录器、Cookie Jar
- `test_m3`：WebCrypto、Canvas/WebGL、OfflineAudioContext、URL/存储/IndexedDB
- `test_m4`：真实网络、Cookie、重定向、Abort、navigate、动态脚本、挂起请求销毁

## 设计边界

- DOM 为轻量实现，不包含完整 HTML5 解析、CSS 布局和盒模型。
- Canvas/WebGL/Audio 以确定性模型和 Profile 参数为主，不保证与真实 GPU/DSP 像素级一致。
- WebCrypto 覆盖常用摘要、HMAC、AES、PBKDF2/HKDF；RSA/ECDSA/Ed25519/JWK 等尚未完整实现。
- 真实网络当前以 HTTP/1.1 为主，尚未覆盖 HTTP/2/3、WebSocket 数据帧和完整 CORS 语义。
- Worker 为轻量模拟；iframe 与 DOM wrapper 的完整原型/生命周期一致性仍在 M5 推进。
- 站点脚本与风控策略会变化，案例结果以实时运行情况为准。

## 参与贡献

欢迎提交 issue、文档改进和新的通用能力。贡献前请阅读 [CONTRIBUTING.md](CONTRIBUTING.md) 和 [docs/development.md](docs/development.md)。

## 版本记录

见 [CHANGELOG.md](CHANGELOG.md)。

## 免责声明

本项目仅用于授权的安全研究、互操作性和学习。请勿用于未经授权的访问、攻击或绕过访问控制。使用者应自行承担合规责任。
