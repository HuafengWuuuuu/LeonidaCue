# Leonida Cue Native

面向 Windows x64 的 GTA VI 简体中文字幕 Mod，当前开发版为 **0.8.28**。适配游戏 1.0.2.1 的离线单机环境，通过 VODKA 的 VISE 接口运行。

插件读取游戏中的音频资源标识和播放进度，在本地字幕索引中查找对应的时间段，通过游戏原生字幕系统显示路人对话、警务语音、电台节目和歌词。运行时不需要 Python。未确认资源或不支持的游戏版本可能无法显示字幕。

**字幕需要单独下载。** 打开[上游 v1.2.0 发布页](https://github.com/liusihang/GTAVI-LocalizationPlus-Translations/releases/tag/v1.2.0)，下载 [pack.zh-Hans.zip](https://github.com/liusihang/GTAVI-LocalizationPlus-Translations/releases/download/v1.2.0/pack.zh-Hans.zip)，保持原压缩包不变。按构建说明配置游戏及 GameSub 资源路径，再运行 `./scripts/catalog.ps1` 生成本机专用索引。此仓库不提供字幕库或预生成的 catalog.bin。

[构建与安装](docs/BUILD.md) · [0.9 开发计划](docs/PLAN-090.md) · [依赖与参考](docs/DEPENDENCIES.md)

## 当前行为

- 依照原始时间轴显示字幕，优先保留游戏原生对白并检查重复内容。
- 路人按对话组和距离选择，新组最多三条，计入上一组尚未结束的句子后最多六条。
- 电台节目与音乐分别选择来源。按游戏内接收电平、距离和连续播放情况判断，其他音效的响度不会额外抬高门槛。
- 四类默认阈值可在游戏中调整。警务和电台节目为 −35 dBFS，路人为 −37 dBFS，音乐为 −40 dBFS。

## 游戏内操作

| 操作 | 功能 |
| --- | --- |
| F11 | 开关设置面板 |
| 逗号 / 句号 | 选择上一项或下一项 |
| Page Up / Page Down | 调严或调松选中项 |
| End / Home | 重置选中项或开关过滤 |
| 手柄 View + 右摇杆按键 | 按住约半秒进入或退出手柄模式，右摇杆上下选择、左右调整 |
| 面板内 Ctrl+R | 开关详细诊断 |
| 面板内 Ctrl+T | 手动开关本地游戏音频录制 |

普通游玩无需开启详细诊断或录音。运行记录位于游戏 app 目录下的 leonida-diagnostics 和 leonida-recordings。提交问题前请检查内容，避免公开个人记录。

## 项目布局

| 路径 | 内容 |
| --- | --- |
| [src](src) | ASI 入口、播放状态、音量、分组和字幕显示 |
| [runtime](runtime) | 游戏内 Luau 面板 |
| [scripts](scripts) | 配置、编译、索引生成、安装与测试脚本 |
| [tools](tools) | Python 资源映射、离线分析与回放工具 |
| [tests](tests) | C++ 及 Python 回归测试 |
| [third_party](third_party) | MinHook 源码与原许可 |
| [docs](docs) | 当前构建说明、依赖及开发计划 |

游戏、启动器和 SDK 需自行准备。构建输出及本地配置放在项目旁边的同名 .local 目录中。
