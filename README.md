# Leonida Cue Native

**简体中文** · [English](README.en.md)

为《Grand Theft Auto VI》的路人对话、警务语音、电台节目和歌曲歌词补充简体中文字幕。每类都可选择**原生字幕、原生通知或自定义**，自定义支持双语字幕和滚动歌词。

[**下载安装器**](https://github.com/HuafengWuuuuu/LeonidaCue/releases) · [反馈问题](https://github.com/HuafengWuuuuu/LeonidaCue/issues) · [字幕库项目](https://github.com/liusihang/GTAVI-LocalizationPlus-Translations)

![白昼街景中同时显示警务无线电字幕和双语滚动歌词](docs/screenshots/radio-lyrics-latest.webp)

## 字幕类别

四类字幕独立筛选，可以同时显示。

| 类别 | 显示规则 |
|---|---|
| 路人对话 | 优先显示附近的对话组。支持头顶字幕，与常规字幕栏共用最多 6 条的槽位，三种显示模式均可开启。 |
| 警务语音 | 逐条判断无线电和其他警务语音，符合条件的多条语音可同时显示。 |
| 电台节目 | 同时显示一路节目，优先选择距离较近、声音较清晰的音源。 |
| 歌曲歌词 | 跟随一首歌的播放进度，自定义模式可滚动显示并预告下一句。 |

![路人头顶显示无背景对白字幕，画面同时显示双语歌词](docs/screenshots/overhead-subtitles-latest.webp)

## 安装

### 1. VISE 前置

- **Hosted 启动器**（VODKA、LMB 0.8.x 等）需要 **VISE 0.7.1 或更新版本**，推荐 1.0.1 或更新版本。
  - **已实机测试**：VODKA、LMB 0.8.1 的原生字幕、原生通知和自定义布局均正常。
  - **未详细测试**：早期 LMB 0.6.x/0.7.x、Bogdy、ReVictory 等其他 Hosted 启动器尚未逐一完整验证。
- **Native 启动器**（LMB 0.9.x、Darner Native、Hustler、CoinTosser 等）必须使用 **VISE 1.0.0 或更新版本**，推荐 1.0.1 或更新版本。旧版 VISE 无法识别 Native 扩展节区镜像。
  - **已实机测试**：
    - **Darner Native**（`v2026.12.25.01` + VISE 1.0.1）的原生字幕、原生通知和自定义布局均正常。
    - **LMB 0.9.1**（+ VISE 1.0.1）的原生字幕和自定义布局正常。原生通知模式受上游兼容限制暂不可用，需等待上游适配更新。
  - **未详细测试**：CoinTosser、LarpSandwich Native、Coroq / Kelvaroq 等其他 Native 启动器尚未逐一完整验证。如遇异常，欢迎反馈。

两类启动器都需要 VISE 的 Luau 插件。已装好前置可直接进入第二步。否则从 [VISE Releases](https://github.com/letilav0/VISE/releases/latest) 下载 Windows x64 Runner Bundle，完整解压后运行 `Install-VISE.cmd`，选择 **Install / Update VISE** 并按提示选择启动器目录。

### 2. 安装器

1. 退出游戏和启动器。从 [Releases](https://github.com/HuafengWuuuuu/LeonidaCue/releases) 下载并运行 `LeonidaInstaller.exe`。
2. 确认自动识别的 VISE 目录。也可将实际使用的 `vise_core.dll` 拖入安装器。
3. 可通过「新增」导入最多 8 款自定义 `.ttf` 或 `.ttc` 字体，随后在字体下拉列表中选择并预览。面板快捷键默认为主键盘的 `=`，点击按键即可修改。
4. 点击「立即安装」或「更新 / 修复」。

![安装器窗口，包含 VISE 路径、字体下拉预览和面板快捷键](docs/screenshots/installer-latest.webp)

**手动安装**可下载同一发布页的 `LeonidaCue-*-manual.zip`，解压后按[手动安装说明](docs/manual-install.txt)将文件复制到 VISE 对应的 `plugins` 和 `scripts` 目录。

## 游戏内设置

按 `=` 或自定义快捷键打开设置面板。在左侧选择类别，再在顶部选择显示方式。

- **内容与过滤**可按类别开关字幕、调节轻声过滤、设置说话人或歌名。路人页可选「头顶+原栏」或「仅头顶」，音乐页可在自定义模式开启滚动歌词。
- **外观与布局**可调整自定义字幕的位置、字体和背景，并切换「仅中文」或「中文与原文」。完成后点击「保存」。
- **通用**集中控制轻声过滤、全局显示说话人和自定义字幕平滑动效。

![游戏内半透明字幕设置面板](docs/screenshots/settings-panel-latest.webp)

## 更新、卸载与回滚

退出游戏和启动器后运行安装器。「更新 / 修复」会保留个人设置，「卸载」移除 Mod 和字幕资源并保留设置，「回滚备份」恢复上一次安装、更新或卸载前的状态。更新时可从发布页重新下载安装器。

## 常见问题

- **LMB 0.9.x 下原生通知模式为什么不可用？** 受 LMB 0.9.x 与 VISE 的上游兼容限制影响，原生通知模式暂不可用，需等待上游适配更新。在此之前，请选用**原生字幕**或**自定义布局**模式。如需使用原生通知模式，可改用 **Darner Native** 或 **Hosted 启动器**（如 VODKA、LMB 0.8.x）。
- **为什么有些声音没有字幕？** 可能尚未收录、未匹配、低于过滤阈值，或游戏原生字幕优先显示。可在「内容与过滤」中把该类滑杆向左拖，降低门槛。
- **面板打不开或没有字幕怎么办？** 检查 VISE、Luau 和所选安装目录。如果 `vise.log` 中出现 `Leonida Cue: overlay_draw unavailable`，检查 VISE 的叠加层设置。面板能打开时可查看字幕库和映射表状态，必要时运行「更新 / 修复」。
- **需要另下字幕库吗？** 安装器和手动包都内置双语字幕库。

字幕匹配和显示在本机完成，测试模式的诊断采集默认关闭。

## 鸣谢

- [GTAVI LocalizationPlus Translations](https://github.com/liusihang/GTAVI-LocalizationPlus-Translations/releases/tag/v1.4.0) — 提供 v1.4.0 的简体中文译文、原文和时间轴。
- [LeonidaSub](https://github.com/Rakanrkk/LeonidaSub) — 本项目在字幕展示与路人头顶字幕等功能实现中参考了该项目的相关思路。
- [VISE](https://github.com/letilav0/VISE) 提供插件运行环境和绘制接口。
- [MinHook](https://github.com/TsudaKageyu/minhook) 提供观察游戏音频处理的底层支持。
- [Google Noto Sans SC](https://fonts.google.com/specimen/Noto+Sans+SC) 是默认字幕字体。

## 开发与贡献

[构建与测试指南](docs/BUILD.md) · [贡献指南](CONTRIBUTING.md) · [行为准则](CODE_OF_CONDUCT.md) · [安全问题报告](SECURITY.md)

## 开源协议

本项目源代码和文档采用 [MIT License](LICENSE)。第三方依赖和字幕译文等遵循各自的许可，详见[第三方声明](THIRD_PARTY_NOTICES.md)及[字幕库许可](https://github.com/liusihang/GTAVI-LocalizationPlus-Translations/blob/v1.4.0/LICENSE-TRANSLATIONS.md)。
