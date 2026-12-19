# Leonida Cue Native

为 GTA VI 离线单机补充简体中文字幕。路人闲聊、警务语音、电台节目和逐句歌词都通过游戏原生字幕系统显示，沿用游戏的字体和样式。

## 兼容性

适用于 **Windows x64、GTA VI 1.0.2.1**。当前源码只需构建一次，生成的同一套文件可用于两个启动器。

| 启动器 | 安装位置 | 验证情况 |
| --- | --- | --- |
| VODKA | `vodka.exe` 所在目录，通常为 `app/` | 已有实机使用记录 |
| LARP | `larp.exe` 所在目录，LarpCity 为 `Larp/bin/` | LarpCity 1.3.1 已通过离线检查，待实机验证 |

> [Releases](https://github.com/HuafengWuuuuu/LeonidaCue/releases) 中的 0.8.29 安装包仅适用于 VODKA。LARP 支持已加入主分支，通用安装包发布前请按下方[构建说明](#构建)使用源码。

## 安装

本 Mod 需要 **VISE**。如果启动器未集成 VISE，请先从 [VISE 官方发布页](https://github.com/letilav0/VISE/releases) 下载并安装。已集成或已自行安装的玩家无需重复安装。

1. 确认 VISE 的 Luau 插件已启用，退出游戏。将安装包或构建产物中的 `plugins` 和 `scripts` 合并到上表对应目录。升级时保留自己的 `LeonidaCue.ini`。
2. 从[上游简体中文 v1.2.0](https://github.com/liusihang/GTAVI-LocalizationPlus-Translations/releases/tag/v1.2.0) 下载 [pack.zh-Hans.zip](https://github.com/liusihang/GTAVI-LocalizationPlus-Translations/releases/download/v1.2.0/pack.zh-Hans.zip)。保留原文件名和压缩格式，放进该目录下的 `plugins/LeonidaCue/`。
3. 按平常的方式启动游戏。首次运行时后台生成本地字幕索引，按 **F11** 可查看准备状态。完成后自动生效，以后启动会复用缓存。

```text
启动器运行目录/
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

按 **F11** 打开或关闭面板。警务和电台默认 −35 dBFS，路人 −37 dBFS，音乐 −40 dBFS。调高阈值可减少远处或微弱声音的字幕，调低则会显示更多内容。

| 按键 | 功能 |
| --- | --- |
| ← / → 或逗号 / 句号 | 选择字幕类别 |
| Page Up / Page Down | 调高或调低当前类别的阈值 |
| End | 恢复当前类别的默认阈值 |
| Home | 开关音量过滤 |

## 排查

**按 F11 没有面板**　检查 `plugins/LeonidaAudioBridge.asi`、`plugins/vise-luau.asi` 和 `scripts/diagnostic.luau` 是否在同一启动器的运行目录下。

**找不到游戏目录**　插件自动读取本次启动传入的游戏路径，也支持 VODKA 的 `launcher-config.json` 和 LarpCity 的 `game-dir.txt`。如果仍无法定位，请在 `plugins/LeonidaCue/LeonidaCue.ini` 的 `[LeonidaCue]` 下填写 `GameDir=`。等号后写包含 `game_scarlett_master.exe` 和 `audio.rpf` 的完整目录，保存为 UTF-8 后重启。手动路径优先，留空恢复自动查找。

**字幕包校验失败**　请使用上述版本的原始 ZIP。其他版本或重新打包的文件不会覆盖有效缓存。若索引生成失败，请检查游戏版本和插件目录写入权限。

## 构建

安装 Visual Studio 2022 的 C++ 工具、Windows SDK 和 .NET Framework 4.8。在 x64 Developer PowerShell 中进入源码根目录，将参数替换为包含 `vise.h` 的 VISE SDK 目录。

```powershell
./build.ps1 -Vise '路径\include'
```

将 `build/app/` 内的 `plugins` 和 `scripts` 复制到对应启动器的运行目录。使用 LARP 时直接放入 `bin/`，无需新建 `app/`。

## 依赖与致谢

- VISE C ABI 和 Luau 提供插件回调与面板。随附的 [MinHook](https://github.com/TsudaKageyu/minhook) 用于观察音频处理，见[原许可](third_party/minhook/LICENSE.txt)。本地索引工具使用 Windows 自带的 SQLite 和 .NET Framework。
- [GTAVI LocalizationPlus Translations](https://github.com/liusihang/GTAVI-LocalizationPlus-Translations) 提供译文和时间轴，使用请遵循[上游许可](https://github.com/liusihang/GTAVI-LocalizationPlus-Translations/blob/main/LICENSE-TRANSLATIONS.md)。本仓库和发行包均不附带字幕库、游戏资源或预生成索引。
