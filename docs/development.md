# 开发指南

本文面向需要修改核心代码、补充环境能力或发布版本的贡献者。

---

## 1. 仓库与依赖

- 核心源码：`src/`
- 构建文件：`BUILD.gn`
- 案例：`examples/`
- 测试：`tests/`
- 开发工具：`tools/`

运行时依赖：

- Windows x64
- 对应 CPython 版本的头文件与 import library
- 已构建的 V8/Chromium 产物依赖（由 `BUILD.gn` 链接）

构建依赖：

- Chromium 156 源码 checkout
- depot_tools（`gn.bat`、`autoninja.bat`）
- Visual Studio / Chromium 工具链

---

## 2. 构建

### 2.1 目录联接与构建入口

在 Chromium 源树中创建指向本仓库的目录联接，名称为 `lengjing_engine`：

```powershell
cmd /c mklink /J "E:\SoftWare\chromium-156.0.8078.47.1\src\lengjing_engine" "E:\SoftWare\LinChuanV8\lengjing-engine"
```

Chromium 根目录 `BUILD.gn` 中需要存在：

```gn
group("lengjing_engine_all") {
  deps = [ "//lengjing_engine:lengjing_engine" ]
}
```

或运行：

```powershell
powershell -File tools\build.ps1
```

### 2.2 Python 版本参数

`BUILD.gn` 中：

```gn
declare_args() {
  lengjing_engine_python_include = "D:/miniconda/Include"
  lengjing_engine_python_lib = "D:/miniconda/libs/python313.lib"
}

shared_library("lengjing_engine") {
  ...
  output_name = "LengJingEngine"
  output_extension = "pyd"
}
```

构建 Python 3.10 时，在 `out\Mirage\args.gn` 覆盖：

```gn
lengjing_engine_python_include = "D:/miniconda/envs/WebCrawlerReverse/include"
lengjing_engine_python_lib = "D:/miniconda/envs/WebCrawlerReverse/libs/python310.lib"
```

然后：

```powershell
cd E:\SoftWare\chromium-156.0.8078.47.1\src
gn gen out/Mirage
autoninja -C out/Mirage lengjing_engine
```

输出：

```text
out/Mirage/LengJingEngine.pyd
out/Mirage/snapshot_blob.bin
out/Mirage/v8_context_snapshot.bin
out/Mirage/icudtl.dat
```

> 切换 Python 版本后需要重新 `gn gen` 并编译；不要混用不同 Python ABI 的 `.pyd`。

### 2.3 安装到 Python 环境

构建后，将以下四个文件放入目标 Python 的 `site-packages`（或任意在 `sys.path` 中的目录）：

- `LengJingEngine.pyd`
- `snapshot_blob.bin`
- `v8_context_snapshot.bin`
- `icudtl.dat`

验证：

```powershell
python -c "import LengJingEngine; print(LengJingEngine.__version__)"
```

或使用发布/内部构建流程生成 wheel 后 `pip install`。

---

## 3. 兼容层代码生成

`src/env/compat_shims.inc` 由生成器根据采集数据生成，不要手工修改生成文件。

```powershell
python tools\gen_compat_shims.py
```

输入位于 `tools/compat_data/`：

- `probe_spec.json`：Window 方法与构造器清单、导航相关定义；
- `real_missing_win.json`：真实浏览器缺失属性采集结果；
- `real_cs_iframe.json`、`real_cs_trace.json`：CSSStyleDeclaration 与访问轨迹数据；
- `iframe_shim.js`：iframe contentWindow 行为实现片段。

生成器输出：

```text
src/env/compat_shims.inc
```

修改 `tools/compat_data` 或生成逻辑后，重新生成并重新编译核心：

```powershell
python tools\gen_compat_shims.py
# 然后在 Chromium src 下执行 autoninja -C out/Mirage lengjing_engine
```

---

## 4. 调试

### 4.1 JS 错误与脚本定位

`ctx.eval(source, name="https://example.com/app.js")` 中的 `name` 会出现在错误栈中。Python 侧捕获：

```python
try:
    ctx.eval("window.bad();", name="https://example.com/app.js")
except LengJingEngine.JSError as exc:
    print(exc)
```

脚本错误也会写入工具对象：

```js
__lengjing__.lastError
```

### 4.2 跟踪 DOM 调用

设置环境变量：

```powershell
$env:LENGJING_ENGINE_TRACE_DOM = "1"
```

会在 stderr 打印 DOM 调用、脚本执行与错误信息，便于定位脚本读取了哪个缺失 API。

### 4.3 跟踪 Profile / 环境访问

```powershell
$env:LENGJING_ENGINE_TRACE_PROFILE = "1"
```

用于观察 Profile 属性读取。

### 4.4 网络排查

- `__lengjing__.netLog.entries` 查看已记录请求的 URL/headers/body/cookie；
- 确认需要真实请求时开启 `config={"real_network": True}`；
- 使用 `proxy` 抓包或本地代理定位 TLS/HTTP 问题；
- 动态脚本加载失败时监听 `s.onerror` 并检查 `ctx.eval` 返回结果；
- 注意站点风控、频率限制和 Cookie 有效期。

### 4.5 数据目录

V8 需要 `snapshot_blob.bin`、`v8_context_snapshot.bin`、`icudtl.dat`。默认查找 `.pyd` 同目录；也可设置：

```powershell
$env:LENGJING_ENGINE_DATA_DIR = "D:\path\to\data"
```

---

## 5. 测试

测试位于 `tests/`：

| 测试 | 覆盖范围 |
|---|---|
| `test_m0.py` | 值转换、Profile 合并、Cookie/Storage、错误、多 Context、线程 |
| `test_m1.py` | 事件循环、微任务、逻辑时间、expose、wrapNative、MessageChannel、形状 |
| `test_m2.py` | DOM、选择器、page.load、事件、可信输入、XHR 记录器、Cookie |
| `test_m3.py` | Crypto、Canvas/WebGL、Audio、URL/存储/IndexedDB |
| `test_m4.py` | 真实网络、Cookie、重定向、abort、navigate、动态脚本、挂起网络销毁 |

运行：

```powershell
python tests\test_m0.py
python tests\test_m1.py
python tests\test_m2.py
python tests\test_m3.py
python tests\test_m4.py
```

指定产物目录：

```powershell
python tests\test_m4.py "D:\miniconda\envs\WebCrawlerReverse\Lib\site-packages"
```

环境变量方式：

```powershell
$env:LENGJING_ENGINE_OUT = "D:\miniconda\envs\WebCrawlerReverse\Lib\site-packages"
python tests\test_m4.py
```

新增逻辑时建议：

- 在对应里程碑测试中加入最小可复现断言；
- 生命周期/线程改动必须覆盖关闭和异常路径；
- 网络行为优先使用本地 `http.server` 测试，避免依赖外网站点。

---

## 6. 调试工具

`tools/oracle/` 提供形状探针：

```powershell
# 采集 lengjing-engine 侧报告
python tools\oracle\run_chrome.py   # 需要已启动远程调试端口的 Chrome/Mirage
python tools\oracle\run_lengjing_engine.py
```

探针脚本为 `tools/oracle/probe.js`，可用于比较环境属性形状、函数名称/长度/原型描述符等。

---

## 7. 打包与版本发布

### 7.1 版本位置

发布新版本时需要同步更新：

- `src/python/module.cc` 中 `__version__`
- 打包脚本/元数据中的发行版本
- `CHANGELOG.md`

发行名与导入名：

- 发行名：`lengjing-engine`
- Python 导入：`LengJingEngine`
- 构建产物：`LengJingEngine.pyd`

### 7.2 Wheel 内容

当前平台 wheel 应包含：

```text
LengJingEngine.pyd
snapshot_blob.bin
v8_context_snapshot.bin
icudtl.dat
lengjing_engine-<version>.dist-info/
```

Wheel 元数据示例：

```text
Name: lengjing-engine
Version: <version>
Requires-Python: >=3.10,<3.11
```

> wheel 文件名按 PEP 427 会将发行名规范化为 `lengjing_engine-...whl`；Python 导入名仍为 `LengJingEngine`。

### 7.3 发布前检查清单

1. `python tools\gen_compat_shims.py` 生成结果已同步；
2. 目标 Python 版本完成构建；
3. `test_m0`–`test_m4` 全部通过；
4. 在干净虚拟环境中安装 wheel，验证 `import LengJingEngine`；
5. 运行核心示例（至少 `h5st`、`union_h5st`、`abogus`、`zp_stoken` 等）；证书/接口受站点策略变化影响时记录说明；
6. 检查不包含本地路径、Cookie、凭证、调试产物、缓存和敏感配置；
7. 更新 `CHANGELOG.md`；
8. 再执行发布（未经明确指令不要推送 release 或上传 PyPI）。

### 7.4 源码发布说明

当前项目没有独立可用的 sdist 构建路径：源码编译依赖完整 Chromium checkout、depot_tools 和对应 Python 头/库。发布前应在文档中明确支持的 Python 版本，并按版本构建 wheel；abi3 单 wheel 属于 M6 目标。

---

## 8. 编码约定

### Python

- 案例脚本采用类封装，`run()` 作为入口；
- 使用类型标注，路径使用 `pathlib.Path`；
- 不在案例中硬编码本机绝对路径；
- 避免吞掉异常但不记录；需要忽略的错误注明原因；
- 网络案例输出完整响应，不随意截断响应体。

### C++

- 源码遵循现有格式与命名；
- 新增 V8 API 时保持 `v8::HandleScope` / Context Scope 和必要的 Locker；
- 跨线程不传递 V8 Local/Global，改用纯数据结构并在 JS 线程解析；
- 新增网络异步回调必须注册到 `EventLoop` pending 机制，避免在 Isolate 销毁后访问 V8；
- 修改 DOM/原型表面时同步补充回归测试。

### 文档

- 文档放在 `docs/`，入口为 `docs/index.md`；
- 新增公开 API 时同步更新 `docs/python-api.md` 或 `docs/javascript-api.md`；
- 文档中的代码片段要能在当前版本直接运行或明确标注前提。

---

## 9. 贡献流程

1. 新建分支并保持提交聚焦；
2. 修改代码与测试；
3. 运行全部可运行测试；
4. 更新文档与 `CHANGELOG.md`（若用户可见变更）；
5. 提交 Pull Request 前确认没有包含 Cookie、Token、私钥或本机路径。

详细贡献规范见根目录 [CONTRIBUTING.md](../CONTRIBUTING.md)。
