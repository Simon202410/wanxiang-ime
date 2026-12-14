# 万象拼音 · Wanxiang IME

跨平台输入法前端仓库。Android 与 Windows 各自独立构建，共用 EVO 引擎、方案及发布基础设施。

| 平台 | 工程 | 状态 |
| --- | --- | --- |
| Android | [platforms/android](platforms/android/README.md) | 已有前端；迁移分支验证中 |
| Windows | [platforms/windows](platforms/windows/) | 已导入 Nightly；EVO x86/x64 编译验证阶段 |

## 开发

- Android：从 `platforms/android/` 运行 Gradle Wrapper，保留原有构建、签名、SDK 和诊断流程。
- Windows：在 `platforms/windows/` 使用 Visual Studio/MSBuild；初始移植保持上游工程结构，见 [EVO 接入说明](docs/windows/migration.md)。
- `shared/` 用于跨平台版本、来源锁定与资源准备；不复制引擎和词库仓库。
- `.github/workflows/` 是唯一自动执行的 CI 入口。

内核 [librime-evo](https://github.com/amzxyz/librime-evo)、[Lua](https://github.com/amzxyz/librime-evo-lua)、[Octagram](https://github.com/amzxyz/librime-evo-octagram) 及 [万象方案](https://github.com/amzxyz/rime-wanxiang) 继续独立维护。

正式分支为 `wanxiang`，开发分支为 `dev`。临时迁移分支不得发布正式安装包。Windows 版在产品身份隔离、部署和输入测试完成之前不得作为万象正式版分发。

许可证：[各平台许可说明](LICENSE.md)。Windows 来源：[小狼毫](https://github.com/rime/weasel)。
