# 贡献指南

欢迎为 lengjing-engine 提交问题、文档改进和通用能力补丁。

## 开始之前

- 仅提交用于合法授权的安全研究与互操作性代码；
- 不要在 issue、PR、测试或示例中提交真实账号 Cookie、Token、私钥或未脱敏的会话数据；
- 涉及站点差异的案例请说明目标站点脚本版本和接口变化。

## 开发环境

- Windows x64；
- CPython 3.10 / 3.13 及对应头文件和 import library；
- Chromium 156 源码 checkout 与 depot_tools。

构建、调试、代码生成和打包流程见 [docs/development.md](docs/development.md)。

## 提交前检查

1. 对应 Python 版本构建成功；
2. 运行相关测试：
   ```powershell
   python tests\test_m0.py
   python tests\test_m1.py
   python tests\test_m2.py
   python tests\test_m3.py
   python tests\test_m4.py
   ```
3. 修改 `tools/compat_data` 或生成器时，运行：
   ```powershell
   python tools\gen_compat_shims.py
   ```
4. 修改公开 API 或行为时同步更新 `docs/`；
5. 更新 `CHANGELOG.md`（若为用户可见变化）；
6. 确认未包含本机绝对路径、Cookie、Token 或构建缓存。

## 代码规范

### Python

- 案例使用类封装和 `run()` 入口；
- 使用类型标注；
- 路径使用 `pathlib.Path`；
- 不要静默吞掉重要异常；
- 案例输出完整端到端响应，不随意截断。

### C++

- 保持现有模块边界和命名风格；
- 跨线程不传递 V8 Handle；
- 更新网络异步逻辑时考虑 Isolate/Context 销毁顺序；
- 新增环境 API 后补充测试。

### 文档

- 新文档放入 `docs/`，并在 `docs/index.md` 登记；
- 代码示例应可直接运行，且不依赖未声明的环境；
- 中文为主，技术名词保留英文。

## Issue 建议内容

- 版本和 Python/wheel 信息；
- 最小复现代码；
- 完整 `JSError` 信息；
- 网络问题附 `netLog` 摘要（脱敏）；
- 构建问题附 `args.gn` 与 `gn`/`ninja` 错误。

## 许可与合规

提交贡献即表示你有权提供该代码，并同意项目在后续版本中按项目许可证分发。请勿提交来自第三方受限代码或未授权抓取的敏感内容。
