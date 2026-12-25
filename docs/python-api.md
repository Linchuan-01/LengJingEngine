# Python API

> [文档首页](index.md) › Python API

本文档描述 `LengJingEngine` 暴露的 Python 类、方法、配置项和生命周期规则。

模块入口：

```python
import LengJingEngine

print(LengJingEngine.__version__)
```

---

## Runtime

```python
LengJingEngine.Runtime(
    fingerprint=None,
    config=None,
    tool_namespace="__lengjing__",
    time_mode="",
)
```

`Runtime` 管理一个 V8 Isolate、默认 Profile、事件循环共享配置和可选的 Chromium `//net` 服务。

### 参数

| 参数 | 类型 | 默认值 | 说明 |
|---|---|---|---|
| `fingerprint` | `dict \| LengJingEngine.Fingerprint \| None` | `None` | 与内置 Chrome 156 Win64 Profile 深合并的覆盖配置 |
| `config` | `dict \| None` | `None` | 运行配置，见下表 |
| `tool_namespace` | `str` | `"__lengjing__"` | 注入到 JS 全局的工具对象名称 |
| `time_mode` | `str` | `""` | `"logical"` 或 `"system"`；空字符串跟随 `config`/默认逻辑时间 |

### `config` 选项

| 键 | 类型 | 说明 |
|---|---|---|
| `real_network` | `bool` | 是否启用 Chromium `//net` 真实网络，默认 `False` |
| `proxy` | `str` | 代理规则，例如 `"http://127.0.0.1:7890"` |
| `timezone` | `str` | IANA 时区，例如 `"Asia/Shanghai"` |
| `locale` | `str` | 默认 locale，例如 `"zh-CN"` |
| `time.mode` / `time_mode` | `str` | `"logical"` 或 `"system"` |
| `timezone`/`locale` 优先级 | — | 进程内首次初始化时生效，详见“注意事项” |

> 时区和 locale 由 ICU/V8 进程级设置决定。同一进程内后续 Runtime 若指定不同值，会继续使用首次设置的值并打印提示；多指纹时推荐使用多进程。

### 方法

| 方法 | 说明 |
|---|---|
| `new_context(url="")` | 创建页面上下文，返回 `Context` |
| `close()` | 标记 Runtime 已关闭；后续 `new_context`/`eval` 会报错 |
| `runtime.fingerprint` | 返回当前运行时 Profile 的 `Fingerprint` 副本 |
| `__enter__` / `__exit__` | 支持 `with` 语句，退出时调用 `close()` |

示例：

```python
with LengJingEngine.Runtime(
    fingerprint={"navigator": {"userAgent": "CustomUA"}},
    config={
        "real_network": True,
        "proxy": "http://127.0.0.1:7890",
        "timezone": "Asia/Shanghai",
    },
) as runtime:
    ctx = runtime.new_context(url="https://example.com/")
    # ...
    ctx.close()
```

---

## Context

```python
ctx = runtime.new_context(url="https://example.com/")
```

`Context` 对应一个页面实例，拥有独立的 JS 全局环境、DOM、Cookie/Storage、事件循环和网络请求记录。

### `eval`

```python
ctx.eval(source, name="", to_py=False)
```

| 参数 | 类型 | 默认值 | 说明 |
|---|---|---|---|
| `source` | `str` | 必填 | JavaScript 源码 |
| `name` | `str` | `""` | 用于错误栈和 `//# sourceURL` 风格定位的资源名 |
| `to_py` | `bool` | `False` | 兼容参数；当前版本会始终把返回值转换为 Python 值 |

返回值支持 `None`、`bool`、数字、字符串、列表、字典等常见类型。JS 抛出的错误会转换为 `LengJingEngine.JSError`（继承自 `RuntimeError`）。

示例：

```python
result = ctx.eval("({a: 1, b: [2, 3]})")
print(result)  # {'a': 1, 'b': [2, 3]}
```

### `expose`

```python
ctx.expose(obj, name=None, **kwargs)
```

把 Python 数据或可调用对象暴露到 JS 工具的 `data` 对象下（默认路径为 `__lengjing__.data.<name>`）。

支持的调用形式：

```python
ctx.expose(42, "answer")
# JS: __lengjing__.data.answer === 42

ctx.expose({"html": "<html></html>", "baseURL": "https://example.com/"}, "snapshot")
# JS: __lengjing__.data.snapshot.html

ctx.expose(lambda s: print(s), "log")
# JS: __lengjing__.data.log("hello")

ctx.expose({"a": 1, "b": 2})
# JS: __lengjing__.data.a === 1, __lengjing__.data.b === 2

ctx.expose(answer=42)
# JS: __lengjing__.data.answer === 42
```

说明：

- 可调用对象会作为 JS 函数桥接，参数和返回值经过 Python/V8 转换。
- `dict` 配合单参数调用时，按字典键批量暴露。
- 其他对象必须提供 `name`（位置参数或关键字）。
- 暴露对象保存在 `Context` 生命周期内，释放 `Context` 后失效。

### 事件循环控制

| 方法 | 说明 |
|---|---|
| `ctx.advance(ms=0)` | 推进事件循环时钟并执行到期任务；逻辑时间模式下推进虚拟时钟，系统时间模式下执行当前到期任务 |
| `ctx.sleep(ms=0)` | 逻辑时间模式下等价于调用 `advance(ms)`；系统时间模式下真实等待并执行到期任务 |
| `ctx.tick(ms=0)` | `advance(ms)` 的别名，用于逐帧/逐步推进 |
| `ctx.drain()` | 执行当前已到期的任务，不推进时间之外的额外等待 |
| `ctx.drain_microtasks()` | 只执行 Promise/微任务队列 |
| `ctx.loop` | 返回提供 `advance/sleep/tick/drain/drain_microtasks` 的事件循环门面（实现上复用当前 Context） |

逻辑时间模式下，`setTimeout`、`setInterval`、微任务、网络完成回调都由上述方法驱动。系统时间模式下，定时器和真实网络回调依赖真实时间推进。

### `navigate`

```python
result = ctx.navigate(url, headers=None)
```

通过 Chromium `//net` 获取文档并加载页面脚本。需要 `real_network=True`，否则抛出 `JSError`/`RuntimeError`。

请求头可以通过 `headers` 字典传入：

```python
result = ctx.navigate(
    "https://example.com/page",
    headers={"Accept": "text/html", "X-Test": "1"},
)
print(result)
# {'status': 200, 'url': 'https://example.com/page'}
```

行为：

- 使用页面 Cookie Jar 自动附加 `Cookie`，响应中的 `Set-Cookie` 写回内存 Cookie Jar。
- 解析返回 HTML 并执行页面内脚本。
- 更新 `document.URL`、`location`、`location.href`。
- 返回 `{"status": int, "url": final_url}`。
- 当前实现对 `//net` 请求是同步 Python 调用，适合签名/挑战类脚本；不适合长连接流式场景。

### `close` 与上下文管理

```python
ctx.close()          # 显式关闭页面
with runtime.new_context() as ctx:
    ...
```

关闭 Context 会：

1. 停止事件循环并清理挂起定时器与任务。
2. 在隔离锁保护下释放挂起网络回调持有的 V8 Handle。
3. 清理 DOM、Cookie、Storage、XHR 状态与暴露对象。
4. 之后继续 `eval` 会抛出 `RuntimeError: context is closed`。

### 生命周期与线程安全

- 一个 `Runtime` 可以在同一线程创建多个 `Context`。
- `Context` 在关闭前不应跨线程并发调用。
- `eval`/`navigate` 期间 C++ 执行会释放 Python GIL，以便其他 Python 线程推进自己的 Runtime/进行网络工作；不要在同一个 Context 上并发调用。
- 关闭页面或 Runtime 时不要求调用方 `sleep` 等待挂起请求，底层会取消并回收在途网络任务。
- Python 推荐每个线程/任务使用独立 Runtime 或独立 Context，避免共享 JS 状态。

---

## Fingerprint

`Fingerprint` 描述浏览器环境参数。内置默认值为 Chrome 156 Windows x64。

```python
fp = LengJingEngine.Fingerprint.chrome156_win64()
```

### 方法

| 方法 | 返回值 | 说明 |
|---|---|---|
| `Fingerprint.chrome156_win64()` | `Fingerprint` | 创建默认 Chrome 156 Windows x64 Profile |
| `fp.merge(overrides)` | `Fingerprint` | 返回合并后的新 Profile；嵌套对象深合并，标量覆盖 |
| `fp.to_dict()` | `dict` | 导出当前 Profile 配置 |
| `fp.validate()` | `list[str]` | 返回一致性诊断信息列表；为空表示通过 |

示例：

```python
fp = LengJingEngine.Fingerprint.chrome156_win64().merge({
    "navigator": {
        "userAgent": (
            "Mozilla/5.0 (Windows NT 10.0; Win64; x64) "
            "AppleWebKit/537.36 (KHTML, like Gecko) Chrome/156.0.0.0 Safari/537.36"
        ),
        "languages": ["zh-CN", "zh"],
        "hardwareConcurrency": 8,
    },
    "screen": {
        "width": 1920,
        "height": 1080,
    },
    "timezone": "Asia/Shanghai",
    "locale": "zh-CN",
})

print(fp.validate())
runtime = LengJingEngine.Runtime(fingerprint=fp)
```

也可以通过普通 `dict` 直接传入 `Runtime(fingerprint=...)`，行为等价于与默认 Profile 合并。

### 常见 Profile 字段

| 分组 | 示例字段 |
|---|---|
| `navigator` | `userAgent`、`platform`、`language`、`languages`、`hardwareConcurrency`、`deviceMemory`、`plugins`、`mimeTypes`、`userAgentData`、`connection` |
| `screen` | `width`、`height`、`availWidth`、`availHeight`、`colorDepth`、`pixelDepth`、`orientation` |
| `window` | `screenX`、`screenY`、`devicePixelRatio`、`innerWidth`、`innerHeight` |
| `webgl` | `VENDOR`、`RENDERER`、`UNMASKED_VENDOR_WEBGL`、`UNMASKED_RENDERER_WEBGL`、各类上限参数 |
| `canvas` | `toDataURL.png`、`toDataURL.jpeg`、`toDataURL.webp` 固定返回值 |
| `timezone` | IANA 时区名称 |
| `locale` | locale 名称 |
| `plugins` / `mimeTypes` | 插件与 MIME 描述对象 |
| `fonts` | 字体检测列表 |

完整默认值可通过以下方式查看：

```python
import json
import LengJingEngine

profile = LengJingEngine.Fingerprint.chrome156_win64().to_dict()
print(json.dumps(profile, ensure_ascii=False, indent=2))
```

---

## 异常与错误处理

模块提供：

```python
LengJingEngine.JSError  # RuntimeError 子类
```

常见错误：

| 异常 | 场景 |
|---|---|
| `LengJingEngine.JSError` | JS 编译/运行错误、`navigate` 加载失败 |
| `TypeError` | `fingerprint`、`config`、`expose`、`headers` 参数类型错误 |
| `RuntimeError` | Context/Runtime 已关闭、`expose` 名称无效等 |

示例：

```python
try:
    ctx.eval("throw new Error('boom')")
except LengJingEngine.JSError as exc:
    print("JS error:", exc)

try:
    LengJingEngine.Runtime(config={"real_network": False}).new_context().navigate("https://example.com")
except LengJingEngine.JSError as exc:
    print("navigate error:", exc)
```

`ctx.eval` 的错误栈会带有 `name` 参数指定的脚本名，便于定位动态脚本：

```python
ctx.eval("throw new Error('bad')", name="https://example.com/app.js")
```

---

## 常用示例

### 读取和写入 Cookie

```python
with LengJingEngine.Runtime() as runtime:
    ctx = runtime.new_context(url="https://example.com/")
    ctx.eval("document.cookie = 'a=1; path=/';")
    ctx.eval("document.cookie = 'b=2; path=/; max-age=3600';")
    print(ctx.eval("document.cookie"))
    ctx.close()
```

### 执行页面快照

```python
with LengJingEngine.Runtime() as runtime:
    ctx = runtime.new_context(url="https://example.com/")
    ctx.expose(
        {
            "baseURL": "https://example.com/",
            "html": "<html><body><script src='/app.js'></script></body></html>",
            "headers": [],
            "resources": {
                "https://example.com/app.js": "window.loaded = 1;",
            },
        },
        "snapshot",
    )
    ctx.eval("__lengjing__.page.load(__lengjing__.data.snapshot)")
    print(ctx.eval("window.loaded"))
    ctx.close()
```

### 等待异步网络结果

```python
import time
import LengJingEngine

with LengJingEngine.Runtime(config={"real_network": True}) as runtime:
    ctx = runtime.new_context(url="https://example.com/")
    ctx.eval("""
        window.__data = null;
        fetch("https://example.com/data")
          .then(r => r.text())
          .then(t => { window.__data = t; })
          .catch(e => { window.__data = "ERR:" + e; });
    """)
    for _ in range(100):
        ctx.advance(20)
        time.sleep(0.01)
        if ctx.eval("window.__data !== null"):
            break
    print(ctx.eval("window.__data"))
    ctx.close()
```

更多 Page 内 JS 能力见 [JavaScript API](javascript-api.md)，网络细节见 [网络能力](network.md)。
