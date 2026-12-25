# 贡献指南

欢迎为 lengjing-engine 提交问题、文档改进和新案例。

## 开始之前

- 仅提交用于合法授权安全研究与互操作性的代码和案例；
- 不要在 issue、PR、测试或示例中提交真实账号 Cookie、Token、私钥或未脱敏的会话数据；
- 涉及站点差异的案例请说明目标站点脚本版本和接口变化。

## 运行测试

安装 `lengjing-engine` 后运行回归测试：

```powershell
python tests\test_m0.py
python tests\test_m1.py
python tests\test_m2.py
python tests\test_m3.py
python tests\test_m4.py
```

如果 `LengJingEngine` 不在默认当前 Python 环境，可指定已安装目录：

```powershell
$env:LENGJING_ENGINE_OUT = "D:\path\to\site-packages"
python tests\test_m4.py
```

## 提交前检查

1. 相关测试通过；
2. 新增或修改公开 API 时同步更新 `docs/` 与 `README.md`；
3. 修改兼容层数据或生成器时运行 `python tools\gen_compat_shims.py`；
4. 更新 `CHANGELOG.md`（用户可见变化）；
5. 确认未包含本机绝对路径、Cookie、Token 或调试产物。

## 代码规范

### Python

- 案例使用类封装和 `run()` 入口；
- 使用类型标注；
- 路径使用 `pathlib.Path`，不要硬编码本机路径；
- 不要静默吞掉重要异常；
- 案例输出完整端到端响应，不随意截断。

### C++

- 保持现有模块边界和命名风格；
- 跨线程不传递 V8 Handle；
- 网络异步回调必须考虑 Isolate/Context 销毁顺序；
- 新增环境 API 后补充回归测试。

### 文档

- 公开 API 文档放在 `docs/`，并在 `docs/index.md` 登记；
- 示例代码应可直接运行，且不依赖未声明的前提；
- 中文为主，技术名词保留英文。

## Issue 建议内容

- 版本和 Python 环境信息；
- 最小复现代码；
- 完整 `JSError` 信息；
- 网络问题附 `netLog` 摘要（脱敏）；
- 涉及站点时说明目标页面和当前脚本版本。

## 许可与合规

提交贡献即表示你有权提供该代码，并同意项目在后续版本中按项目许可证分发。请勿提交来自第三方受限代码或未授权抓取的敏感内容。
