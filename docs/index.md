# lengjing-engine 文档

本目录包含 lengjing-engine 的用户指南、API 参考和开发文档。

## 文档地图

| 文档 | 适合读者 | 内容 |
|---|---|---|
| [入门指南](getting-started.md) | 新用户 | 安装/构建、第一个程序、核心概念 |
| [Python API](python-api.md) | 使用者 | Runtime、Context、Fingerprint、异常与生命周期 |
| [JavaScript API](javascript-api.md) | 逆向/案例开发者 | JS 全局环境、`__lengjing__` 工具对象、DOM、事件 |
| [网络能力](network.md) | 需要真实请求的用户 | `real_network`、fetch/XHR、Cookie、动态脚本、清理机制 |
| [环境与指纹](environment.md) | 反检测/指纹相关开发 | Profile、兼容层、WebCrypto、Canvas/WebGL/Audio |
| [架构设计](architecture.md) | 维护者/贡献者 | 模块划分、执行模型、线程与生命周期、构建集成 |
| [开发指南](development.md) | 贡献者 | 构建、代码生成、调试、测试、打包与发布清单 |
| [常见问题](troubleshooting.md) | 所有用户 | 导入失败、构建失败、网络/站点问题排查 |
| [路线图与边界](roadmap.md) | 所有用户 | M0–M6 里程碑、当前限制、后续方向 |

## 推荐阅读顺序

### 第一次使用

1. [入门指南](getting-started.md)
2. [Python API](python-api.md)
3. [JavaScript API](javascript-api.md)
4. [示例索引](../examples/README.md)

### 编写真实站点案例

1. [网络能力](network.md)
2. [环境与指纹](environment.md)
3. [常见问题](troubleshooting.md)
4. [示例索引](../examples/README.md)

### 参与开发

1. [架构设计](architecture.md)
2. [开发指南](development.md)
3. [路线图与边界](roadmap.md)
4. [贡献指南](../CONTRIBUTING.md)

## 版本

当前文档对应 `lengjing-engine 0.1.0`。
