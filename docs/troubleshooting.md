# 常见问题排查

本文档汇总安装、构建、运行时和案例执行中的常见问题。

---

## 1. 导入问题

### `ModuleNotFoundError: No module named 'LengJingEngine'`

检查：

1. 是否已安装匹配当前 Python 的 wheel：
   ```powershell
   python -m pip show lengjing-engine
   ```
2. 手动放置构建产物时，`LengJingEngine.pyd` 是否在当前 `sys.path` 中。
3. 导入大小写必须为 `LengJingEngine`（不是 `lengjing_engine` 或 `lengjing-engine`）。

### `ImportError: DLL load failed while importing LengJingEngine`

常见原因：

- **Python 版本不匹配**：例如用 Python 3.13 加载为 Python 3.10 编译的 `LengJingEngine.pyd`。请使用对应版本重新构建或安装匹配 wheel。
- **32/64 位不匹配**：当前只支持 x64。
- **缺少配套数据文件**：确认 `snapshot_blob.bin`、`v8_context_snapshot.bin`、`icudtl.dat` 与 `.pyd` 同目录，或设置 `LENGJING_ENGINE_DATA_DIR`。
- **缺少系统运行库**：安装最新的 Visual C++ Redistributable，或确认使用的是完整构建产物而非单独拷贝的 pyd。

### `Unable to initialize V8 snapshot` 或启动即失败

- 检查数据文件位置：
  ```powershell
  $env:LENGJING_ENGINE_DATA_DIR = "D:\path\to\data"
  ```
- 确认该目录同时包含三个数据文件，且与当前构建产物匹配。

---

## 2. 运行时问题

### `RuntimeError: context is closed` / `runtime is closed`

原因：

- 调用了 `ctx.close()` 或离开 `with` 后继续 `ctx.eval`；
- `Runtime.close()` 后继续创建 Context。

解决：在生命周期内完成操作，或重新创建 Context/Runtime。

### JS 报错但不知道哪段脚本出错

- 给 `ctx.eval` 传入可识别的 `name`：
  ```python
  ctx.eval(source, name="https://example.com/app.js")
  ```
- 查看异常 `LengJingEngine.JSError` 的内容；
- 在脚本内部读取 `__lengjing__.lastError`；
- 开启 DOM 跟踪日志：
  ```powershell
  $env:LENGJING_ENGINE_TRACE_DOM = "1"
  ```

### 定时器 / Promise 没有执行

- 默认逻辑时间模式下，需要主动驱动事件循环：
  ```python
  ctx.advance(100)
  # 或
  ctx.drain()
  ctx.drain_microtasks()
  ```
- `await` 的 Promise 或 `fetch` 完成后仍需继续 `advance/drain` 才能执行后续回调。
- 系统时间模式下，`setTimeout` 需要真实时间或 `ctx.sleep(ms)`；逻辑时间模式下 `sleep` 推进虚拟时间。

### 真实网络请求没有结果

- 确认 `real_network=True`；默认记录器模式不会发起真实请求，只会记录 `netLog` 并返回空响应。
- 异步 `fetch` / 异步 XHR 需要推进事件循环。
- `ctx.navigate` 必须使用 `real_network=True`，否则抛出错误。
- 检查代理是否可用，必要时使用 `config={"proxy": "..."}`。
- 检查目标站点是否需要 Cookie、特定 headers、时间戳或 h5st 签名。

### 出现 `timezone '...' ignored; process already uses '...'`

这是 V8/ICU 进程级时区限制：同一进程内首次设置的 timezone/locale 生效，后续 Runtime 不同设置会被忽略。

解决：需要不同时区指纹时使用多个进程。

---

## 3. 站点/案例排查

### 页面脚本调用 `fetch` / XHR 返回 403

这类问题通常不在 lengjing-engine 内核，而在站点脚本/风控策略或运行时入口：

1. **站点脚本更新**：例如 JD 主站改为 `js_security_v3_0.1.4.js` + `ParamsSign` + `js-security-v3-rac.js`，旧版 `js_security_v3_main.js` / `ParamsSignMain` / `rac-beta` 可能被拒绝。
2. **缺少行为上报**：部分站点要求 `behavior_report` 等请求的真实响应（如 `labels: F4`），使用 `real_network=True` 自动处理通常比手工 FakeXHR 更可靠。
3. **Cookie/会话过期**：部分接口绑定 Cookie/UA/时间窗口。
4. **频率/风控瞬时拒绝**：同一 IP 连续请求时可能偶发 403；案例中可通过短暂等待、重试或降低频率处理，但不能绕过站点策略。
5. **刚生成的 token 立即使用**：少数站点需要等待行为标记/远程配置生效，案例中可适当等待并重试。

排查步骤：

- 打开 `__lengjing__.netLog.entries` 确认请求参数与请求体；
- 在真实浏览器中确认当前脚本 URL、函数名、appId 和接口参数；
- 使用 `real_network=True` 重放并对比浏览器请求；
- 对比 h5st/token 分段长度、`labels`、`behavior_report` 响应；
- 若站点脚本已变更，更新案例的脚本 URL、入口脚本和签名入口。

### 案例中的脚本/接口失效

- 站点接口、脚本版本和风控策略会变化；案例是参考实现，不保证永久有效。
- 运行前检查 `examples/README.md` 中的依赖和说明。
- 案例默认输出完整响应；若输出很长，请保存到文件查看：
  ```powershell
  python examples\lengjing_engine_abogus.py > abogus_result.txt
  ```

### `ddddocr` / `cv2` / `numpy` 缺失

- `lengjing_engine_tax.py` 需要 `ddddocr`（可选，仅 OCR 需要）；
- `lengjing_engine_tdc.py` 需要 `opencv-python` 与 `numpy`；
- 安装：
  ```powershell
  python -m pip install ddddocr opencv-python numpy
  ```

### 动态脚本没有执行

- `appendChild` / `insertBefore` 自动加载外部脚本依赖 `real_network=True`；离线模式下请把脚本内容放入 `page.load` 的 `resources` 或手动 `ctx.eval`。
- 检查脚本 `type` 是否为经典 JS 类型。
- 监听 `onerror` 并检查 HTTP 状态是否非 2xx。
- 嵌套脚本会在当前脚本执行结束后执行，不要在插入后立即假定它已经执行；可通过 `onload` 观察。

---

## 4. 构建问题

### `gn gen` 找不到 `//lengjing_engine:lengjing_engine`

检查：

1. Chromium 源树中存在目录联接：
   ```powershell
   cmd /c mklink /J "E:\SoftWare\chromium-156.0.8078.47.1\src\lengjing_engine" "E:\SoftWare\LinChuanV8\lengjing-engine"
   ```
2. Chromium 根目录 `BUILD.gn` 中有：
   ```gn
   group("lengjing_engine_all") {
     deps = [ "//lengjing_engine:lengjing_engine" ]
   }
   ```
3. 重新执行 `gn gen out/Mirage`。

### 链接或加载时报 Python 符号错误

`lengjing_engine_python_include` 与 `lengjing_engine_python_lib` 必须来自同一个 Python 环境，不能混用 3.10/3.13 的头文件和库。

修改 `args.gn` 后必须重新 `gn gen`，并清理后重新构建：

```powershell
gn gen out/Mirage
autoninja -C out/Mirage lengjing_engine
```

### 编译日志出现 `unsafe-buffers ... bad test against path '../../'`

这是 Chromium 的 unsafe-buffers 静态检查提示，当前 `BUILD.gn` 已对 `lengjing_engine` 目标关闭对应告警；若仍出现错误，确认使用的是项目自带 `BUILD.gn` 的 `cflags` 配置。

### 构建脚本无法创建 junction

`tools/build.ps1` 创建的目录联接名是 `lengjing_engine`。如果目标已存在且指向旧路径：

```powershell
cmd /c rmdir "E:\SoftWare\chromium-156.0.8078.47.1\src\lengjing_engine"
powershell -File tools\build.ps1
```

---

## 5. 性能与内存

- 一个 Runtime 创建一个 V8 Isolate，创建成本较高；可在同一任务的多个页面之间复用 Runtime。
- 每个 Context 关闭后会清空 DOM、Cookie、Storage、事件循环和挂起网络回调。
- DOM 节点被 JS wrapper 引用但已移除时，部分节点会保留在 `orphans_`/`retired_` 中，避免释放后访问崩溃；长时间高频重建 DOM 的页面内存会增长，建议按任务周期重建 Context/Runtime。
- 默认不写磁盘；如果内存占用敏感，避免在同一 Runtime 中无限创建未关闭的 Context。

---

## 6. 还有问题？

收集以下信息再排查：

1. `LengJingEngine.__version__`
2. Python 版本与 wheel 文件名
3. 最小复现代码（不包含真实 Cookie/敏感数据）
4. 完整 `JSError` 信息和相关 `ctx.eval(..., name=...)`
5. 若涉及网络：请求 URL、`netLog` 记录、是否 `real_network=True`、目标站点脚本版本
6. 若涉及构建：`args.gn` 中 Python 路径、`gn gen` 与 `ninja` 错误日志
