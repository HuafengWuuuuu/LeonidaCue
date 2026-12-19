# Leonida Cue Native

为 GTA VI 离线单机补充简体中文字幕，覆盖路人对话、警务语音、电台节目和逐句歌词。适用于 **Windows x64 和游戏 1.0.2.1**。VODKA 与 LARP 共用一个安装包。

## 安装

本 Mod 需要 **VISE**。如果启动器未集成 VISE，请先从 [VISE 官方发布页](https://github.com/letilav0/VISE/releases) 下载并安装。已集成或已自行安装的玩家无需重复安装。

确认 VISE 的 Luau 插件已启用。退出游戏后，按下表选择解压位置。

| 启动器 | 解压位置 |
| --- | --- |
| VODKA | `vodka.exe` 所在目录，通常为 `app/` |
| LARP | `larp.exe` 所在目录，LarpCity 为 `Larp/bin/` |

1. 把 `LeonidaCue-0.8.30-win64.zip` 解压到上表对应位置，合并 `plugins` 和 `scripts`。升级时保留自己的 `LeonidaCue.ini`。
2. 从[上游简体中文 v1.2.0](https://github.com/liusihang/GTAVI-LocalizationPlus-Translations/releases/tag/v1.2.0) 下载 [pack.zh-Hans.zip](https://github.com/liusihang/GTAVI-LocalizationPlus-Translations/releases/download/v1.2.0/pack.zh-Hans.zip)。保留原文件名和压缩格式，放进该目录下的 `plugins/LeonidaCue/`。
3. 按平常的方式启动游戏。首次运行时后台生成本地字幕索引，按 **F11** 可查看准备状态。完成后自动生效，以后启动会复用缓存。

```text
app/ 或 Larp/bin/
├── plugins/
│   ├── LeonidaAudioBridge.asi
│   └── LeonidaCue/
│       ├── LeonidaCatalog.exe
│       ├── LeonidaCue.ini
│       ├── MinHook-LICENSE.txt
│       └── pack.zh-Hans.zip     ← 单独下载，保持压缩
└── scripts/
    └── diagnostic.luau
```

## 工作原理

- **建立索引**　工具自动定位游戏目录，在本机核对游戏文件和字幕包，将游戏音频目录、曲目编号与字幕时间轴关联。字幕包和生成的索引均留在本机。
- **跟随播放**　插件通过 VISE 获取回调和原生查询结果，结合游戏内部的播放实例、采样位置及混音数据查找当前台词。
- **原生显示**　插件将字幕提交给游戏原生字幕系统，优先保留游戏对白并检查重复内容。

资源无法唯一对应时可能跳过。没有可靠说话人信息时使用“调度”“路人”等通用称呼。游戏内电平用于过滤过弱的音源，不能保证每句字幕都能在复杂环境声中听清。

## 设置

按 **F11** 打开或关闭面板。用 **← / →** 或 **逗号 / 句号** 选择类别，**Page Up / Page Down** 调整阈值，**End** 重置当前项，**Home** 开关过滤。默认阈值为警务和电台 −35 dBFS、路人 −37 dBFS、音乐 −40 dBFS。

## 排查

若 F11 提示找不到游戏目录，请检查启动器配置。插件优先读取本次启动传入的游戏路径，也支持 VODKA 的 `launcher-config.json` 和 LarpCity 的 `game-dir.txt`。仍无法定位时，在 `plugins/LeonidaCue/LeonidaCue.ini` 的 `[LeonidaCue]` 下填写 `GameDir=`，等号后写包含 `game_scarlett_master.exe` 和 `audio.rpf` 的完整目录，保存为 UTF-8 后重启。手动路径优先，留空恢复自动查找。

若 F11 提示缺少字幕包或校验失败，请使用上述版本的原始 ZIP。其他版本或重新打包的文件不会覆盖有效缓存。若索引生成失败，请检查游戏版本、启动器游戏目录和插件目录写入权限。更换游戏版本后需要重新确认兼容性。

## 构建与来源

使用 Visual Studio 2022 的 x64 Developer PowerShell，安装 C++ 工具、Windows SDK 和 .NET Framework 4.8，指定含 `vise.h` 的 VISE SDK 目录。在发行源码根目录运行 `./build.ps1 -Vise '路径\include'`，成品在 `build/app/`。

- VISE C ABI 和 Luau 提供插件回调与面板。随附的 [MinHook](https://github.com/TsudaKageyu/minhook) 用于观察音频处理，见[原许可](third_party/minhook/LICENSE.txt)。本地索引工具使用 Windows 自带的 SQLite 和 .NET Framework。
- [GTAVI LocalizationPlus Translations](https://github.com/liusihang/GTAVI-LocalizationPlus-Translations) 提供译文和时间轴，使用请遵循[上游许可](https://github.com/liusihang/GTAVI-LocalizationPlus-Translations/blob/main/LICENSE-TRANSLATIONS.md)。本仓库和发行包均不附带字幕库、游戏资源或预生成索引。
