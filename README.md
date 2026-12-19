# Leonida Cue Native

为 GTA VI 离线单机补充简体中文字幕，覆盖路人对话、警务语音、电台节目和逐句歌词。适用于 **Windows x64、游戏 1.0.2.1 和支持 VISE 的 VODKA**。

## 安装

1. 退出游戏，把本项目 Releases 中的 `LeonidaCue-0.8.29-win64.zip` 解压到 VODKA 的 `app` 目录，让 `plugins` 和 `scripts` 与现有目录合并。
2. 从[上游简体中文 v1.2.0](https://github.com/liusihang/GTAVI-LocalizationPlus-Translations/releases/tag/v1.2.0) 下载 [pack.zh-Hans.zip](https://github.com/liusihang/GTAVI-LocalizationPlus-Translations/releases/download/v1.2.0/pack.zh-Hans.zip)。保留原文件名和压缩格式，放进 `app/plugins/LeonidaCue/`。
3. 按平常的方式启动游戏。首次运行时后台生成本地字幕索引，按 **F11** 可查看进度。完成后自动生效，以后启动会复用缓存。

```text
app/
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

无需安装 FishSub、GameSub 或 Python。请避免同时加载其他提供相同字幕的插件。更新本 Mod 时如需保留个人配置，请保留自己的 INI 文件。

## 工作原理

- **建立索引**　工具读取启动器 `launcher-config.json` 中的 `paths.gameDir`，在本机核对游戏文件和字幕包，将游戏音频目录、曲目编号与字幕时间轴关联。字幕包和生成的索引均留在本机。
- **跟随播放**　插件通过 VISE 获取回调和原生查询结果，结合游戏内部的播放实例、采样位置及混音数据查找当前台词。仅加载资源不会触发字幕。无需录音识别或声音指纹。
- **原生显示**　插件将字幕提交给游戏原生字幕系统，优先保留游戏对白并检查重复内容。路人按对话组和距离选择，当前最多三条，计入上一组尚未结束的句子后最多六条。电台节目和歌词各自选择一路，可以同时出现。

资源无法唯一对应时可能跳过。没有可靠说话人信息时使用“调度”“路人”等通用称呼。游戏内电平用于过滤过弱的音源，不能保证每句字幕都能在复杂环境声中听清。

## 设置

按 **F11** 打开或关闭面板。用 **← / →** 或 **逗号 / 句号** 选择类别，**Page Up / Page Down** 调整阈值，**End** 重置当前项，**Home** 开关过滤。默认阈值为警务和电台 −35 dBFS、路人 −37 dBFS、音乐 −40 dBFS。

`plugins/LeonidaCue/LeonidaCue.ini` 默认使用普通模式。修改后重启游戏。

```ini
[LeonidaCue]
TestMode=0
```

- **0**　只运行字幕及设置功能，不录音、不写游戏状态或字幕跟踪日志。诊断快捷键无效。
- **1**　启用本地字幕跟踪日志。打开 F11 面板后，**Ctrl+R** 手动开关详细采集，**Ctrl+T** 手动开关游戏进程录音。数据分别保存在 `app/leonida-diagnostics/` 和 `app/leonida-recordings/`。关闭测试模式不会删除已有文件。

## 排查

若 F11 提示缺少字幕包或校验失败，请使用上述版本的原始 ZIP。其他版本或重新打包的文件不会覆盖有效缓存。若索引生成失败，请检查游戏版本、启动器游戏目录和插件目录写入权限。更换游戏版本后需要重新确认兼容性。

## 构建与来源

使用 Visual Studio 2022 的 x64 Developer PowerShell，安装 C++ 工具、Windows SDK 和 .NET Framework 4.8，指定含 `vise.h` 的 VISE SDK 目录。运行 `./build.ps1 -Vise '路径\include'`，成品在 `build/app/`。

- VODKA 的 VISE C ABI 和 Luau 提供插件回调与面板。随附的 [MinHook](https://github.com/TsudaKageyu/minhook) 用于观察音频处理，见[原许可](third_party/minhook/LICENSE.txt)。本地索引工具使用 Windows 自带的 SQLite 和 .NET Framework。
- [GTAVI LocalizationPlus Translations](https://github.com/liusihang/GTAVI-LocalizationPlus-Translations) 提供译文和时间轴，使用请遵循[上游许可](https://github.com/liusihang/GTAVI-LocalizationPlus-Translations/blob/main/LICENSE-TRANSLATIONS.md)。本仓库和发行包均不附带字幕库、游戏资源或预生成索引。
- 字幕提交和所有权检查沿用早期 Leonida Cue 的设计，游戏版本核对参考了 VIper 的字幕签名。
