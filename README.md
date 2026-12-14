# 万象拼音 · Wanxiang IME

跨平台输入法前端仓库。Android 与 Windows 各自独立构建，共用 EVO 引擎、方案及发布基础设施。

| 平台 | 工程 | 状态 |
| --- | --- | --- |
| Android | [platforms/android](platforms/android/README.md) | 已有前端；迁移分支验证中 |
| Windows | [platforms/windows](platforms/windows/) | EVO x86/x64 已接入；独立产品与安装器验证阶段 |

## 开发

- Android：从 `platforms/android/` 运行 Gradle Wrapper，保留原有构建、签名、SDK 和诊断流程。
- Windows：在 `platforms/windows/` 使用 Visual Studio/MSBuild；初始移植保持上游工程结构，见 [EVO 接入说明](docs/windows/migration.md)。
- `shared/` 用于跨平台版本、来源锁定与资源准备；不复制引擎和词库仓库。
- 万象方案由 `shared/tools/bundle-wanxiang-scheme.py` 统一构建，读取 `shared/manifests/wanxiang-scheme.json`，各平台显式指定输出目录。Android 校验 APK 内嵌方案，Windows 仅在公共包基础上过滤移动端专用方案。
- `.github/workflows/` 是唯一自动执行的 CI 入口。

内核 [librime-evo](https://github.com/amzxyz/librime-evo)、[Lua](https://github.com/amzxyz/librime-evo-lua)、[Octagram](https://github.com/amzxyz/librime-evo-octagram) 及 [万象方案](https://github.com/amzxyz/rime-wanxiang) 继续独立维护。

正式分支为 `wanxiang`，开发分支为 `dev`。开发分支按平台路径独立构建；正式分支通过 Release Please 的单个发布 PR 统一发行 Android 与 Windows。

## 统一发行

- `version.txt` 是发行版本来源，日常发布只递增 patch；大版本使用提交正文 `Release-As: 0.2.0` 显式指定。
- 将通过测试的 dev 改动同步到 wanxiang，合并自动生成的 Release Please PR；不要手动推送发布标签。
- 发布 PR 合并后，正式发行工作流自动将实际发布提交同步回 dev，不等待安装包构建。dev 无新增提交时快进，否则普通合并；冲突或并发推送失败时停止，保留远程 dev，修复后重试失败任务。
- 仅更新 `version.txt`、`.release-please-manifest.json` 和 `CHANGELOG.md` 的发布 PR 或版本同步不触发开发测试。实际平台及共享依赖改动仍按路径触发，手动开发构建及正式发行继续读取统一版本。
- 正式构建使用同一 Git 提交和共享内核/插件/方案锁，所有平台验收通过后才发布一个 Release；失败保留草稿，可用工作流 `retry_tag` 重试。
- `release-manifest.json` 和发布说明记录各平台最近实际变更版本；安卓仅在本平台有待安装的更新时提醒。仅同步版本号不表示功能升级。
- 更新共同依赖时维护 `shared/manifests/windows-evo-sdk.json`，使 Windows SDK 与 Android 源码、方案提交匹配。

许可证：[各平台许可说明](LICENSE.md)。Windows 来源：[小狼毫](https://github.com/rime/weasel)。
