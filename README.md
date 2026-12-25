# lengjing-engine

`lengjing-engine`（棱镜引擎，Python 导入名 `LengJingEngine`）是一个可嵌入 CPython 的 V8 浏览器运行时，用于执行和分析前端加密/风控脚本。它提供 BOM、DOM、事件循环、WebCrypto、Canvas/WebGL/Audio 模型，以及基于 Chromium `//net` 的真实网络能力。

> 仅用于授权的安全研究、互操作性和学习用途。请遵守目标网站条款及所在地法律法规。

## 当前状态

- **M0–M3 已完成**：V8 运行时嵌入、事件循环、DOM/page.load、WebCrypto、Canvas/WebGL/Audio、XHR 记录器。
- **M4 真实网络 MVP 已完成**：`real_network=True` 支持 `fetch`/XHR、Cookie、重定向、abort、页面脚本加载、`ctx.navigate`，以及 JS 动态 `<script>` 自动加载与执行。
- **M5/M6 尚未完全展开**：Worker/iframe 深度隔离、完整反检测一致性、Skia/GPU 真实渲染、HTTP/2/3、WebSocket、多版本 abi3 wheel 与 CI 发布。
- **首批参考案例已覆盖**：抖音 abogus、京东 h5st、京东联盟 Union h5st、BOSS zp_stoken、药监局、海关瑞数、腾讯 TDC、税务、欧冶等；各案例的最新返回状态取决于站点当前策略。

## 目录结构

```text
lengjing-engine/
├─ BUILD.gn                 # Chromium GN 构建目标
├─ src/                     # C++ 运行时与 Python 绑定
│  ├─ core/                 # Runtime / Context / EventLoop / JSON / Profile
│  ├─ dom/                  # DOM、解析器、事件与绑定
│  ├─ env/                  # 环境安装、兼容层、扩展 Web API
│  ├─ crypto/               # WebCrypto 与摘要/加密
│  ├─ graphics/             # Canvas / WebGL / Audio
│  ├─ net/                  # Chromium //net 封装、XHR
│  └─ python/               # CPython 模块入口
├─ examples/                # 按类封装的案例脚本与资源
├─ tests/                   # M0–M4 回归测试
├─ tools/                   # 构建脚本、兼容层生成器与形状比对工具
└─ docs/ARCHITECTURE.md     # 架构与实现边界
```

## 构建

需要 Chromium 源码 checkout（当前使用 Chromium 156）和 depot_tools。

```powershell
# 在 Chromium src 目录下建立指向本仓库的 junction
cmd /c mklink /J "E:\SoftWare\chromium-156.0.8078.47.1\src\lengjing_engine" "E:\SoftWare\LinChuanV8\lengjing-engine"
# Chromium 根目录 BUILD.gn 需包含构建入口：
# group("lengjing_engine_all") { deps = [ "//lengjing_engine:lengjing_engine" ] }

cd E:\SoftWare\chromium-156.0.8078.47.1\src
# 按实际 Python 环境设置 out\Mirage\args.gn：
#   lengjing_engine_python_include = "D:/miniconda/Include"
#   lengjing_engine_python_lib = "D:/miniconda/libs/python313.lib"
gn gen out/Mirage
autoninja -C out/Mirage lengjing_engine
```

产物位于 `out/Mirage/`：

- `LengJingEngine.pyd`
- `snapshot_blob.bin`
- `v8_context_snapshot.bin`
- `icudtl.dat`

将以上文件放到同一目录并加入 `sys.path` 即可导入；构建脚本也可参考 `tools/build.ps1`。

## 快速开始

```python
import LengJingEngine

environment = {
    "navigator": {"userAgent": "Mozilla/5.0", "language": "zh-CN"},
    "location": {"href": "https://example.com/", "origin": "https://example.com"},
}

with LengJingEngine.Runtime(
    fingerprint=environment,
    config={"real_network": True, "timezone": "Asia/Shanghai"},
) as runtime:
    ctx = runtime.new_context(url=environment["location"]["href"])
    ctx.eval("document.cookie = 'a=1; path=/';")
    print(ctx.eval("document.cookie"))
    ctx.close()
```

主要接口：

- `LengJingEngine.Runtime(fingerprint=None, config=None, tool_namespace="__lengjing__", time_mode="")`
  - `config`: `real_network`、`proxy`、`timezone`、`locale`、`time_mode`
  - `runtime.new_context(url="")`
  - `runtime.close()`
- `ctx.eval(source, name="", to_py=False)`：在页面上下文执行 JS
- `ctx.expose(obj, name)`：向 JS 暴露 Python 对象（`__lengjing__.data.<name>`）
- `ctx.advance(ms)` / `ctx.sleep(ms)` / `ctx.tick(ms)` / `ctx.drain()`：推进逻辑或系统时钟并执行任务
- `ctx.navigate(url, headers=None)`：通过真实网络加载页面及页面脚本
- JS 侧工具：`__lengjing__.page.load(snapshot)`、`__lengjing__.netLog`、`__lengjing__.wrapNative`、`__lengjing__.eventLoop.sleep`

## 案例

所有案例位于 `examples/`，统一采用“类封装 + `run()` 入口”的写法，资源位于 `examples/assets/`。详见 [examples/README.md](examples/README.md)。

```powershell
# 使用已安装的 lengjing_engine
D:\miniconda\envs\WebCrawlerReverse\python.exe -X utf8 examples\lengjing_engine_union_h5st.py

# 使用开发构建
$env:PYTHONPATH = "E:\SoftWare\chromium-156.0.8078.47.1\src\out\Mirage"
D:\miniconda\python.exe -X utf8 examples\lengjing_engine_h5st.py
```

部分案例依赖额外库：`requests`、`curl_cffi`、`opencv-python`、`numpy`、`ddddocr`（仅 `lengjing_engine_tax.py` 需要，可选）。

## 测试

```powershell
# 开发构建（默认 out/Mirage）
D:\miniconda\python.exe tests\test_m0.py
D:\miniconda\python.exe tests\test_m1.py
D:\miniconda\python.exe tests\test_m2.py
D:\miniconda\python.exe tests\test_m3.py
D:\miniconda\python.exe tests\test_m4.py

# 指定其他产物目录
D:\miniconda\python.exe tests\test_m4.py "D:\miniconda\envs\WebCrawlerReverse\Lib\site-packages"
```

- `test_m0`：eval 类型、指纹合并、location/document/cookie/storage/crypto、错误路径、多上下文、线程并行
- `test_m1`：定时器/微任务、performance 逻辑时钟、expose/wrapNative、MessageChannel、descriptor/toString、时区
- `test_m2`：DOM 解析/选择器/innerHTML/appendChild/style、page.load、事件冒泡/可信输入、XHR 记录器、Cookie Jar
- `test_m3`：WebCrypto、Canvas/WebGL、OfflineAudioContext、编码器、插件/MIME、DOM 原型
- `test_m4`：真实网络 `fetch`/XHR、Cookie、重定向、abort、`page.load`、`navigate`、动态脚本加载、挂起网络清理

## 已知边界

- DOM 为轻量实现：不是完整 HTML5 解析器，无完整 CSS 布局/盒模型，无真实 GPU/Skia 光栅化。
- Canvas/WebGL/Audio 以确定性模型和可覆盖参数为主，不保证与真实 GPU/DSP 指纹像素级一致。
- WebCrypto 覆盖常用摘要、HMAC、AES、PBKDF2/HKDF 等；RSA/ECDSA/Ed25519/JWK 等尚未完整实现。
- 真实网络当前为 HTTP/1.1 为主，HTTP/2/QUIC、WebSocket 数据帧、完整 CORS/Streams 语义仍在后续里程碑。
- Worker 为轻量模拟；iframe 与 DOM wrapper 的完整原型/生命周期一致性仍在 M5 推进。
- 同一进程内多个 Runtime 共享 ICU 时区/locale；需要不同指纹时建议使用多进程。
- 打包目前以对应 CPython 版本的本地 wheel 为主；abi3 单 wheel 与自动构建发布属于 M6。

## 文档

- [examples/README.md](examples/README.md)：案例说明与运行方式
- [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md)：架构、模块、网络和生命周期设计
