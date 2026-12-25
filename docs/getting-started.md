# 入门指南

本文介绍如何安装或构建 lengjing-engine，并运行第一个页面脚本。

## 1. 环境要求

### 运行时

- Windows x64
- CPython 3.10 或 3.13（当前已验证的本地构建版本，其他版本需按相同 Python 版本重新构建）
- 系统需可加载 C++ 运行库

### 从源码构建

额外需要：

- Chromium 156 源码 checkout（当前开发环境：`E:\SoftWare\chromium-156.0.8078.47.1\src`）
- depot_tools（`gn.bat`、`autoninja.bat`）
- Visual Studio C++ 工具链（Chromium 自带 clang-cl 工具链）
- 对应 Python 的 `include` 目录和 `python3xx.lib`

## 2. 使用 wheel 安装

如果已有匹配当前 Python 版本的 wheel：

```powershell
python -m pip install .\lengjing_engine-0.1.0-cp310-cp310-win_amd64.whl
```

验证：

```powershell
python -c "import LengJingEngine; print(LengJingEngine.__version__)"
```

> wheel 的发行名为 `lengjing-engine`，Python 导入名为 `LengJingEngine`。

### 手动放置产物

不使用 pip 时，把以下文件放到同一目录，并将该目录加入 `sys.path`：

- `LengJingEngine.pyd`
- `snapshot_blob.bin`
- `v8_context_snapshot.bin`
- `icudtl.dat`

默认从 `LengJingEngine.pyd` 所在目录查找 V8 snapshot/ICU 数据；也可以用环境变量覆盖：

```powershell
$env:LENGJING_ENGINE_DATA_DIR = "D:\runtime-data"
```

## 3. 从源码构建

### 3.1 创建 Chromium 目录联接

项目目录名为 `lengjing-engine`，Chromium 构建目标通过 `lengjing_engine` 目录引用本项目：

```powershell
cmd /c mklink /J "E:\SoftWare\chromium-156.0.8078.47.1\src\lengjing_engine" "E:\SoftWare\LinChuanV8\lengjing-engine"
```

Chromium 根目录 `BUILD.gn` 需要包含构建入口：

```gn
# lengjing-engine build entry
group("lengjing_engine_all") {
  deps = [ "//lengjing_engine:lengjing_engine" ]
}
```

也可以直接运行仓库内的构建脚本，它会自动创建联接并执行 `gn` 与 `ninja`：

```powershell
powershell -File tools\build.ps1
```

### 3.2 配置 Python 编译参数

`BUILD.gn` 提供两个 GN 参数：

```gn
lengjing_engine_python_include = "D:/miniconda/Include"
lengjing_engine_python_lib = "D:/miniconda/libs/python313.lib"
```

使用 Python 3.10 环境时，在 `out\Mirage\args.gn` 中覆盖：

```gn
lengjing_engine_python_include = "D:/miniconda/envs/WebCrawlerReverse/include"
lengjing_engine_python_lib = "D:/miniconda/envs/WebCrawlerReverse/libs/python310.lib"
```

然后重新生成并构建：

```powershell
cd E:\SoftWare\chromium-156.0.8078.47.1\src
gn gen out/Mirage
autoninja -C out/Mirage lengjing_engine
```

构建产物：

```text
out/Mirage/
├─ LengJingEngine.pyd
├─ snapshot_blob.bin
├─ v8_context_snapshot.bin
└─ icudtl.dat
```

### 3.3 使用开发构建

将 `out/Mirage` 放入 `PYTHONPATH` 即可直接导入：

```powershell
$env:PYTHONPATH = "E:\SoftWare\chromium-156.0.8078.47.1\src\out\Mirage"
python -c "import LengJingEngine; print(LengJingEngine.__version__)"
```

## 4. 第一个程序

```python
import LengJingEngine

environment = {
    "navigator": {
        "userAgent": "Mozilla/5.0",
        "language": "zh-CN",
        "languages": ["zh-CN"],
        "platform": "Win32",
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

with LengJingEngine.Runtime(fingerprint=environment) as runtime:
    ctx = runtime.new_context(url="https://example.com/")

    # 执行 JS，并取回结果
    print(ctx.eval("1 + 2"))
    print(ctx.eval("navigator.userAgent"))

    # 写入 Cookie
    ctx.eval("document.cookie = 'token=hello; path=/';")
    print(ctx.eval("document.cookie"))

    ctx.close()
```

## 5. 页面加载示例

### 离线快照加载

`page.load` 适合把已在 Python 侧获取的页面 HTML、脚本送入 lengjing-engine 环境执行：

```python
import LengJingEngine

with LengJingEngine.Runtime() as runtime:
    ctx = runtime.new_context(url="https://example.com/")
    ctx.expose(
        {
            "baseURL": "https://example.com/",
            "html": '<html><body><script src="https://example.com/app.js"></script></body></html>',
            "headers": [],
            "resources": {
                "https://example.com/app.js": "window.APP_LOADED = 42;",
            },
        },
        "snapshot",
    )
    ctx.eval("__lengjing__.page.load(__lengjing__.data.snapshot);")
    print(ctx.eval("window.APP_LOADED"))
    ctx.close()
```

### 真实网络加载

真实网络需要 `real_network=True`：

```python
import LengJingEngine

with LengJingEngine.Runtime(config={"real_network": True}) as runtime:
    ctx = runtime.new_context()
    result = ctx.navigate("https://example.com/")
    print(result)  # {"status": 200, "url": "..."}
    print(ctx.eval("document.title"))
    ctx.close()
```

## 6. 核心概念

### Runtime

一个 `Runtime` 拥有独立的 V8 Isolate、内存分配器、Profile 和可选的 Chromium `//net` 网络服务。创建代价较高，适合在单个任务或单个站点会话内复用。

### Context

一个 `Context` 对应一个页面，拥有独立的：

- JS 全局对象与原型
- DOM 树和事件系统
- Cookie Jar、localStorage、sessionStorage、IndexedDB
- 事件循环与定时器
- 浏览器环境兼容层

同一 `Runtime` 可以创建多个 `Context`。

### Event Loop

默认使用逻辑时间模式：

- 定时器、网络回调、微任务由 `ctx.advance(ms)`、`ctx.drain()` 等驱动。
- 逻辑时间下 `Date.now()` 与 `new Date()` 的读取会递增，避免静止时间触发脚本检测。
- 使用 `time_mode="system"` 或 `config={"time_mode": "system"}` 时会使用系统时钟。

真实网络的异步 `fetch` / XHR 也通过事件循环完成，因此在 `real_network=True` 下需要推进事件循环才能拿到结果。

### Tool Namespace

默认注入的 JS 工具对象名为 `__lengjing__`，也可以自定义：

```python
runtime = LengJingEngine.Runtime(tool_namespace="__my_tool__")
```

JS 中常用入口：

```js
__lengjing__.page.load(snapshot)
__lengjing__.netLog.entries
__lengjing__.eventLoop.sleep(100)
__lengjing__.data.myValue
```

详细说明见 [JavaScript API](javascript-api.md)。

## 7. 环境自检

仓库测试覆盖 M0–M4：

```powershell
python tests\test_m0.py
python tests\test_m1.py
python tests\test_m2.py
python tests\test_m3.py
python tests\test_m4.py
```

测试默认读取 `out/Mirage`（或已安装版本）；也可以显式传入产物目录：

```powershell
python tests\test_m4.py "D:\path\to\site-packages"
```

或设置：

```powershell
$env:LENGJING_ENGINE_OUT = "D:\path\to\site-packages"
```

## 8. 下一步

- 阅读 [Python API](python-api.md) 了解完整接口
- 阅读 [JavaScript API](javascript-api.md) 了解页面内环境
- 阅读 [网络能力](network.md) 了解真实请求与动态脚本
- 查看 [示例索引](../examples/README.md) 直接运行真实案例
