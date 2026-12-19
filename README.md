# Leonida Cue Native

为 GTA VI 离线单机补充简体中文字幕，覆盖路人对话、警务语音、电台节目和逐句歌词。适用于 **Windows x64，以及支持 VISE 的 VODKA 或 LARP 启动器**。

## 兼容性

- Windows x64
- VODKA 或 LARP 启动器，并已安装 VISE 前置
- 离线单机环境
- 其他启动器和平台尚未验证

## 安装

1. 退出游戏和启动器。确认已安装 VISE 和 Luau 插件，启动器中已设置游戏目录。
2. 从 [Releases](https://github.com/HuafengWuuuuu/LeonidaCue/releases) 下载 Windows x64 安装包，解压后运行 `LeonidaInstaller.exe`。如下载的是独立 EXE，直接运行即可。
3. 确认安装器找到的启动器。也可以点击「选择 EXE」或「选择目录」，或把启动程序、快捷方式、文件夹或 `vise_core.dll` 拖进窗口。多套启动器需分别安装。
4. 等自动检查通过，点击「安装」或「更新或修复」。首次安装会在本机生成字幕映射表，升级时会复用有效的映射表。
5. 看到「安装完成」后正常启动游戏，按 **F11** 打开字幕设置。游戏启动时会核验映射表，缺失或损坏时会尝试从本地字幕包重新生成。

**使用整合版或改名的启动器**　选择平时使用的 EXE，安装器会在同目录和最多五层子目录内查找 VISE。找到多处时，请核对路径并选中实际使用的那套。也可以直接拖入对应的 `vise_core.dll`。安装前仍需通过前置和游戏文件检查，其他启动器的实机兼容性尚未验证。

安装器会复用有效的本地字幕资源，缺失时自动从上游下载简体中文包（约 127 MiB）。也可以点击「离线 ZIP」，选择未经解压的 [pack.zh-Hans.zip v1.2.0](https://github.com/liusihang/GTAVI-LocalizationPlus-Translations/releases/download/v1.2.0/pack.zh-Hans.zip)。

**卸载和回滚**　退出游戏和启动器，打开安装器并确认目录。「卸载」移除插件、字幕包和映射表，保留个人设置、录音及诊断数据。「回滚」可撤销上一次安装、更新或卸载。安装器会在启动器目录下的 `.leonida-install` 中保留备份，卸载后仍会占用磁盘空间。

## 工作原理

- **建立索引**　工具从启动器配置定位游戏目录，在本机核对游戏文件和字幕包，将游戏音频目录、曲目编号与字幕时间轴关联。字幕包和生成的索引均留在本机。
- **跟随播放**　插件通过 VISE 获取回调和原生查询结果，结合游戏内部的播放实例、采样位置及混音数据查找当前台词。
- **字幕显示**　默认使用游戏原生字幕系统，也可以按类别选用自定义布局。两种模式都会优先保留游戏对白并检查重复内容。

资源无法唯一对应时可能跳过。调度语音标为“调度中心”，无法细分身份时使用“路人”等通用称呼。游戏内电平用于过滤过弱的音源，不能保证每句字幕都能在复杂环境声中听清。

## 设置

按 **F11** 打开或关闭面板。用鼠标拖动各类字幕的响度滑块。默认阈值为警务和电台 −35 dBFS、路人 −37 dBFS、音乐 −40 dBFS。

点击「编辑字幕布局」，为每类字幕选择游戏原生或自定义显示。编辑时使用固定示例，拖动字幕可调整位置，拖动选框四角可调整字号。一次拖动算一步，支持「撤销」和「重做」。点击「保存布局」保留修改，按 **Esc** 取消编辑或返回。

自定义字幕用颜色区分说话人，正文和歌词保持白色。多人同时说话时，已显示的句子尽量留在原位。能确认人物身份时，路人会获得临时字母编号，同一人继续说话时会优先沿用原编号。

## 排查

若 F11 提示缺少字幕包或校验失败，请使用上述版本的原始 ZIP。其他版本或重新打包的文件不会覆盖有效缓存。若索引生成失败，请检查游戏版本、启动器游戏目录和插件目录写入权限。更换游戏版本后需要重新确认兼容性。

## 开源协议

本项目源代码和文档使用 [MIT License](LICENSE) 发布。第三方依赖、字幕译文、游戏文件和启动器不包含在本项目许可内，详见 [第三方声明](THIRD_PARTY_NOTICES.md)。

## 参与项目

欢迎通过 GitHub 提交可复现的问题、文档改进和代码贡献。提交前请阅读[贡献指南](CONTRIBUTING.md)、[行为准则](CODE_OF_CONDUCT.md)和[安全问题报告说明](SECURITY.md)。Issue 和 Pull Request 页面提供了对应模板。

## 构建与来源

玩家安装和运行 Mod 无需 Python。开发者使用 Python 3.11 或更高版本，在 Visual Studio 的 x64 开发者命令提示符中运行 `python scripts/build.py --plugin-only --vise "路径\include"`。独立导出的源码包使用 `python build.py --vise "路径\include"`。详见[构建与测试指南](docs/BUILD.md)。

- VODKA 和 LARP 的 VISE C ABI 与 Luau 提供插件回调和面板。随附的 [MinHook](https://github.com/TsudaKageyu/minhook) 用于观察音频处理，见[原许可](third_party/minhook/LICENSE.txt)。本地索引工具使用 Windows 自带的 SQLite 和 .NET Framework。
- [GTAVI LocalizationPlus Translations](https://github.com/liusihang/GTAVI-LocalizationPlus-Translations) 提供译文和时间轴，使用请遵循[上游许可](https://github.com/liusihang/GTAVI-LocalizationPlus-Translations/blob/main/LICENSE-TRANSLATIONS.md)。本仓库和发行包均不附带字幕库、游戏资源或预生成索引。
