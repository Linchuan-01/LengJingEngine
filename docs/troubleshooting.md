# 常见问题排查

> [文档首页](index.md) › 常见问题

## 1. 安装与导入

### `ModuleNotFoundError: No module named 'LengJingEngine'`

- 确认已安装：`python -m pip show lengjing-engine`
- 确认导入名大小写：`import LengJingEngine`（不是 `lengjing_engine`）
- 确认运行脚本使用的 Python 与安装 wheel 的 Python 是同一个环境

### `ImportError: DLL load failed while importing LengJingEngine`

- 安装的 wheel 与当前 Python 版本不匹配。请使用匹配当前 Python 版本的 wheel，或切换到受支持的 Python 版本后重新安装：
  ```powershell
  python -m pip install --force-reinstall lengjing-engine
  ```
- 确认使用 64 位 Python（当前发布面向 Windows x64）。

### 安装后仍提示找不到模块

```powershell
python -m pip show lengjing-engine
python -c "import sys; print(sys.executable); print(sys.path)"
```

确认安装目录和实际运行 Python 的 `sys.path` 一致；虚拟环境/conda 环境之间需要分别安装。

---

## 2. 运行时问题

### `RuntimeError: context is closed` / `runtime is closed`

`ctx.close()`、离开 `with` 语句或 `runtime.close()` 之后，Context/Runtime 不能再使用。请在生命周期内完成调用，或重新创建 Context/Runtime。

### 出现 `LengJingEngine.JSError`

- 给 `ctx.eval` 传入 `name`，错误栈会显示对应脚本 URL：
  ```python
  ctx.eval(source, name="https://example.com/app.js")
  ```
- JS 侧也可查看 `__lengjing__.lastError`。
- 设置 `LENGJING_ENGINE_TRACE_DOM=1` 可打印 DOM/脚本跟踪日志。

### 定时器、Promise 或 `await` 没执行

默认是逻辑时间模式，需要推进事件循环：

```python
ctx.advance(100)
# 或
ctx.drain()
ctx.drain_microtasks()
```

真实网络的异步结果还需要真实网络线程时间，建议配合 `time.sleep`：

```python
import time

for _ in range(100):
    ctx.advance(20)
    time.sleep(0.01)
```

### 真实网络没有结果

- 确认创建 Runtime 时传入 `{"real_network": True}`。
- 默认 `real_network=False` 只记录请求，不发起真实连接。
- `ctx.navigate` 必须使用 `real_network=True`。
- 异步 fetch/XHR 后要推进事件循环并等待网络线程。
- 检查代理设置：`config={"proxy": "http://127.0.0.1:7890"}`。
- 查看 `__lengjing__.netLog.entries` 确认请求 URL、headers、body 和实际调用时机。

### 时区/locale 警告

`timezone '...' ignored; process already uses '...'` 表示同一进程内已有其他时区设置。V8/ICU 时区与 locale 是进程级配置，需要多个时区请使用多进程。

---

## 3. 案例与站点问题

### 案例请求返回 403

通常由站点脚本/风控策略变化或会话状态导致：

1. 检查站点当前安全脚本 URL、脚本版本、入口类名（如 `ParamsSign` / `ParamsSignMain`）是否已更新；
2. 检查是否需要加载动态脚本（`rac.js` 等）以及行为上报响应（如 `behavior_report` 中的 `labels`）；
3. 检查 Cookie 是否过期、是否需要携带特定 Cookie；
4. 短时间高频请求可能被网关瞬时拒绝，案例中通常使用等待和重试处理；
5. 使用 `real_network=True` 运行，观察 `__lengjing__.netLog.entries` 中的请求顺序和参数；
6. 若确认站点脚本已变化，需要更新对应案例的脚本地址、签名入口和请求参数。

### 案例没有输出或输出被截断

案例默认打印完整响应。若响应较大，请重定向到文件：

```powershell
python examples\lengjing_engine_abogus.py > abogus_result.txt
```

### 缺少案例依赖

- `lengjing_engine_tax.py`：可选 `ddddocr`
- `lengjing_engine_tdc.py`：`opencv-python`、`numpy`
- 通用：`requests`、`curl_cffi`

```powershell
python -m pip install requests curl_cffi numpy opencv-python ddddocr
```

### 动态脚本没有执行

- 外部 `<script>` 自动加载依赖 `real_network=True`；离线场景请把内容放入 `page.load` 的 `resources` 或手动 `ctx.eval`。
- 非 2xx HTTP 状态会触发 `error` 而不是 `load`。
- 嵌套脚本会在当前脚本结束后执行，请通过 `onload` 或状态变量等待。
- 只支持经典脚本类型；`type` 为非 JS 类型时按数据块跳过。

---

## 4. 内存与性能

- `Runtime` 创建 V8 Isolate 成本较高，适合在任务内复用。
- 每个 `Context` 关闭后会释放 DOM、Cookie、Storage 和网络状态。
- 高频重建 DOM 时，被 JS wrapper 引用的已移除节点可能在内部保留；长任务建议按周期重建 Context/Runtime。
- 默认不写磁盘，Cookie/Storage/IndexedDB 均为内存状态。

---

## 5. 反馈问题时请提供

1. `LengJingEngine.__version__` 与 Python 版本；
2. 最小复现代码（不包含 Cookie、Token 等敏感数据）；
3. 完整 `JSError` 信息；
4. 网络问题附脱敏后的 `netLog` 摘要、目标 URL 和当前站点脚本版本；
5. 操作系统版本。
