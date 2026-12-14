# Windows 前端迁移说明

## 来源

小狼毫 Nightly `0.17.4.101.78ca35b` 完整原始 Git 树见导入提交 [f2413e2](https://github.com/amzxyz/wanxiang-ime/commit/f2413e2bbb8e5a9a8b33716a43baa5ec19a55a98)。
[来源清单](../../shared/manifests/windows-upstream.json) 固定了上游提交和树对象。原始许可证与第三方声明保留。

## 首期构建

[Windows SDK 锁](../../shared/manifests/windows-evo-sdk.json) 使用 EVO 当前 Nightly 的 MSVC x64/x86 发布归档，包含明确的核心提交及 SHA-256。旧官方内核的子模块已从活动构建中移除。不允许静默回退旧内核；归档被滚动替换时构建应失败，更新锁后再试。

Windows CI 复用 Android 的方案白名单和打包校验，暂时独立固定一次方案提交；安装器尚未改造。现有 WinSparkle 资源仅用于编译验证，不启用上游更新发布。

`windows-build.yml` 构建 x64/x86 并验证 PE 架构、SDK DLL 哈希和 C API 导出。仅上传编译报告，不注册输入法、不打包、不发布安装器。ARM64、完整插件源码快照构建、统一 Release 和 WinSparkle 更新源仍待后续接入。

## 安装与运行边界

目前内部仍为 Weasel，TSF CLSID、Profile GUID、注册表、IPC、服务与用户目录仍使用上游标识。**不要安装或启动该移植版覆盖已有小狼毫。** 必须先隔离产品身份，再在 Windows 测试机验证部署、输入、学习和同步。

MSBuild 为当前唯一支持的迁移构建入口；上游 Xmake 路径、安装器与数据下载脚本是待适配的原始代码。
