# 安装与快速上手

> [文档首页](index.md) › 安装与快速上手

本文面向第一次使用 lengjing-engine 的读者。完整功能说明和大量示例见根目录 [README.md](../README.md)。

## 1. 安装

```bash
pip install lengjing-engine
```

导入名称为 **`LengJingEngine`**（不带下划线）：

```python
import LengJingEngine

print(LengJingEngine.__version__)
```

当前构建面向 Windows x64，已验证 CPython 3.10 与 3.13。请确保安装的 wheel 与当前 Python 版本匹配；pip 会自动选择对应版本。如果暂时没有当前 Python 版本的发布包，请切换到受支持的 Python 版本。

> 普通用户不需要编译源码或准备 Chromium 环境。

---

## 2. 最简单的执行

```python
import LengJingEngine

with LengJingEngine.Runtime() as runtime:
    ctx = runtime.new_context(url="https://example.com/")

    print(ctx.eval("1 + 2"))                      # 3
    print(ctx.eval("[1, 2, 3].map(x => x * 2)"))  # [2, 4, 6]
    print(ctx.eval("navigator.userAgent"))
    print(ctx.eval("navigator.webdriver"))        # False

    ctx.close()
```

默认内置 Chrome 156 Windows x64 浏览器环境，不需要传入配置即可执行常见的浏览器 API。

---

## 3. DOM 操作

```python
import LengJingEngine

with LengJingEngine.Runtime() as runtime:
    ctx = runtime.new_context(url="https://example.com/")
    ctx.eval("""
        document.documentElement.innerHTML = `
          <html><body>
            <div id="app" class="card">Hello</div>
          </body></html>
        `;
    """)
    print(ctx.eval("document.getElementById('app').textContent"))  # Hello
    print(ctx.eval("document.querySelector('.card').className"))    # card
    ctx.close()
```

---

## 4. 加载页面脚本

如果已有 HTML 和 JS 内容，使用 `page.load` 离线执行：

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
                "https://example.com/app.js": "window.VALUE = 42;",
            },
        },
        "snapshot",
    )
    ctx.eval("__lengjing__.page.load(__lengjing__.data.snapshot)")
    print(ctx.eval("window.VALUE"))  # 42
    ctx.close()
```

## 5. 真实网络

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

    # 网络线程需要真实时间完成；同时推进事件循环
    for _ in range(100):
        ctx.advance(20)
        time.sleep(0.01)
        if ctx.eval("window.__result !== ''"):
            break

    print(ctx.eval("window.__result"))
    ctx.close()
```

也可以使用 `ctx.navigate("https://example.com/")` 直接加载页面（同样需要 `real_network=True`）。

---

## 6. 核心概念

### Runtime

一个 V8 Isolate 及其共享配置（指纹、时区、网络服务）。创建成本较高，建议在单个任务中复用。

### Context

一个页面实例，拥有独立的：

- 全局对象、DOM、事件、原型
- Cookie、localStorage、sessionStorage、IndexedDB
- 定时器、事件循环、网络状态
- 环境兼容层

### Fingerprint

指纹配置由默认 Chrome 156 Windows x64 参数加上覆盖项组成：

```python
import LengJingEngine

fp = LengJingEngine.Fingerprint.chrome156_win64().merge({
    "navigator": {"language": "zh-CN", "languages": ["zh-CN"]},
    "screen": {"width": 1920, "height": 1080},
})
print(fp.validate())

runtime = LengJingEngine.Runtime(fingerprint=fp)
```

### 事件循环

默认使用逻辑时间。`setTimeout`、Promise、异步网络结果需要主动推进：

- `ctx.advance(ms)` / `ctx.sleep(ms)`
- `ctx.drain()` / `ctx.drain_microtasks()`
- JS 侧：`__lengjing__.eventLoop.advance(ms)`

真实网络的异步完成同时还需要真实网络线程时间，因此在循环中配合 `time.sleep(...)`。

### 真实网络

- `real_network=False`（默认）：离线记录器，不发真实请求，请求写入 `__lengjing__.netLog.entries`；
- `real_network=True`：由 Chromium `//net` 发起 fetch/XHR，并处理 Cookie/重定向/Abort。

---

## 7. 下一步

- 完整用法和大量代码：[README.md](../README.md)
- Python API 参考：[python-api.md](python-api.md)
- JavaScript 侧能力：[javascript-api.md](javascript-api.md)
- 真实网络细节：[network.md](network.md)
- 实际案例：[examples/README.md](../examples/README.md)
- 遇到问题：[troubleshooting.md](troubleshooting.md)
