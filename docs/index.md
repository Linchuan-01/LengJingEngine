# 文档中心

<p align="center">
  <img src="../assets/logo.svg" width="76" alt="lengjing-engine logo">
</p>

<p align="center">
  <a href="../README.md">项目首页</a> ·
  <a href="getting-started.md">快速上手</a> ·
  <a href="python-api.md">Python API</a> ·
  <a href="javascript-api.md">JavaScript API</a> ·
  <a href="../examples/README.md">案例</a>
</p>

---

## 从这里开始

| 我想…… | 推荐阅读 | 你会看到 |
|---|---|---|
| 安装并运行第一个脚本 | [安装与快速上手](getting-started.md) | 安装方式、最小示例、DOM、`page.load`、真实网络 |
| 了解 Python 侧所有 API | [Python API](python-api.md) | `Runtime`、`Context`、`Fingerprint`、配置项与生命周期 |
| 了解页面内 JS 环境 | [JavaScript API](javascript-api.md) | 全局对象、`__lengjing__` 工具、DOM/事件、动态脚本 |
| 发送真实网络请求 | [网络能力](network.md) | fetch/XHR、Cookie、代理、`navigate`、网络清理 |
| 配置指纹/反检测环境 | [环境与指纹](environment.md) | Profile、兼容层、WebCrypto、Canvas/WebGL/Audio |
| 运行真实站点案例 | [案例索引](../examples/README.md) | 案例列表、类名、依赖、运行命令 |
| 排查报错或站点 403 | [常见问题](troubleshooting.md) | 导入、事件循环、网络和站点变化排查 |
| 了解内部实现 | [架构设计](architecture.md) | 模块职责、线程模型、网络生命周期 |
| 了解里程碑与限制 | [路线图与边界](roadmap.md) | M0–M4 成果、M5/M6 规划与当前限制 |

---

## 文档结构

### 开始使用

- [安装与快速上手](getting-started.md) — 安装、`LengJingEngine` 导入、核心对象
- [案例索引](../examples/README.md) — 可直接运行的完整站点案例

### 使用指南

- [Python API](python-api.md) — Python 调用接口与配置
- [JavaScript API](javascript-api.md) — 页面脚本可用的浏览器环境
- [网络能力](network.md) — 真实网络、Cookie、页面加载、动态脚本
- [环境与指纹](environment.md) — Profile、兼容层、加密与图形模型

### 参考

- [架构设计](architecture.md) — 核心模块与执行模型
- [常见问题](troubleshooting.md) — 常见错误与定位方法
- [路线图与边界](roadmap.md) — 版本状态、限制与后续方向

---

## 推荐阅读顺序

```text
首次使用
  README.md → getting-started.md → examples/README.md

编写站点案例
  python-api.md → javascript-api.md → network.md → environment.md

排查问题
  troubleshooting.md → 对照 netLog 与站点当前脚本
```

---

## 文档版本

当前文档对应 **lengjing-engine 0.1.0**。
