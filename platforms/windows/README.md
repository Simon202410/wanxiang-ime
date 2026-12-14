# 万象拼音 Windows

基于 [小狼毫 Nightly](https://github.com/rime/weasel) 的 GPL-3.0 Windows 前端，使用 librime-evo 和万象 EVO 专用方案。原始源码快照见 [上游来源](../../shared/manifests/windows-upstream.json)，原许可证见 [LICENSE.txt](LICENSE.txt)。

- 产品：万象拼音 / Wanxiang Pinyin；内核标识 `wanxiang-ime`。
- 当前安装器支持 Windows 10/11 的 x86、x64（暂不支持 ARM64）。
- 安装目录：Program Files 下的 wanxiang-ime；用户目录默认 `%APPDATA%\wanxiang-ime`。
- 与小狼毫使用独立 TSF、IPC、服务、注册表及系统 DLL 名称；不会自动迁移旧小狼毫资料。
- 内置万象方案（含 Lua、词库、Rewrite 数据），不下载传统 Rime 方案，不保留上游默认 `weasel.yaml`；界面配置直接来自万象方案的同名文件。Windows 打包时排除 9、14、17、18 键专用方案，保留全键盘及英文方案；不内置体积较大的 DLM 模型。
- Windows 语言栏及可选托盘使用透明镂空细线圆角边框万象绿三态字形：中文「中」、英文小写「a」、英文 Caps Lock 锁定「A」。自动跟随系统任务栏明暗主题；屏幕浮动状态提示采用浅绿 #E2ECE3 底色与深绿字形，在任意背景上保持辨识度。不改变引擎中英文切换或临时 Shift 输入行为；显式方案中文/英文小写图标仍可覆盖默认图标。
- 自动更新暂未接通；手动检查打开 [万象发布页](https://github.com/amzxyz/wanxiang-ime/releases)。

构建和验收详见 [迁移及开发说明](../../docs/windows/migration.md)。内部 Weasel 工程、配置文件名 `weasel.yaml` 暂时保留，方便上游修复同步；它只在万象自己的目录中使用。

新安装统一使用 `wanxiang-ime` 目录及发行标识。若已安装此前的测试版，保留经注册表和安装标记确认的原程序目录；已有用户目录及自定义位置不移动、不删除。内部可执行文件名称、系统 DLL、GUID、注册表结构及 `weasel.yaml` 保持不变。

日常 Windows CI 独立按路径触发。正式发布复用相同的安装器构建与验收流程，与 Android 共用根目录 `version.txt` 和来源锁，仅发布一个 Release。

CI 通过 Visual Studio 自带的 `vswhere.exe` 和 `vcvarsall.bat` 初始化 MSVC，锁定 VS 2022 和 Windows SDK 版本，不依赖第三方 Node.js Action。
