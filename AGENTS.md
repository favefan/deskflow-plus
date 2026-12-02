# Deskflow Plus 开发约定

## 仓库范围

- 本项目在 Deskflow 的 fork 分支中独立开发。可参考上游源码和修复，项目改动不合并回上游仓库。
- 不得在本仓库或上游仓库创建或修改 Pull Request、Issue 或评论。

## 技术栈

- 沿用现有的 C++20、Qt 6 和 CMake，平台集成沿用各平台已有的原生接口和目录结构。
- 构建和测试使用仓库现有流程，参见 [构建说明](docs/dev/build.md)。
