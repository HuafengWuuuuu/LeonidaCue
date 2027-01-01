# 第三方声明

**简体中文** · [English](THIRD_PARTY_NOTICES.en.md)

Leonida Cue Native 的源代码由本项目贡献者以仓库根目录的 [MIT License](LICENSE) 发布。下列项目、运行环境和素材由其他权利人维护，适用各自的授权。

## 随仓库提供

### MinHook

- 用途：观察游戏音频处理函数。
- 版本：1.3.4，源码位于 [`third_party/minhook`](third_party/minhook)。
- 授权：BSD 2-Clause，完整文本见 [`third_party/minhook/LICENSE.txt`](third_party/minhook/LICENSE.txt)。
- 上游项目：[TsudaKageyu/MinHook](https://github.com/TsudaKageyu/minhook)。

### Google Noto Sans SC

- 用途：自定义字幕的默认中文无衬线字体。
- 来源：[Google Fonts / Noto Sans SC](https://fonts.google.com/specimen/Noto+Sans+SC)，随包文件来自 [Noto CJK Sans2.004](https://github.com/notofonts/noto-cjk/releases/tag/Sans2.004)。
- 许可：SIL Open Font License 1.1，完整文本见 [`third_party/fonts/NotoSansSC-OFL.txt`](third_party/fonts/NotoSansSC-OFL.txt)。
- 发布包在 Mod 私有目录中提供 `NotoSansSC-Regular.otf` 和 `NotoSansSC-Bold.otf`。

## 构建或运行时依赖

### VISE

- 用途：为 VODKA 和 LARP 提供插件回调、原生查询、HUD 和 Luau 运行环境。
- 授权：MIT。
- 上游项目：[letilav0/VISE](https://github.com/letilav0/VISE)。
- VISE SDK、运行时和其许可证由用户单独安装，本仓库不重新分发 VISE 二进制文件。

### Luau

- 用途：由 VISE 运行环境提供脚本支持。
- 授权：MIT，版权归 Roblox Corporation、Lua.org 和 PUC-Rio 相关权利人所有。
- 上游项目：[luau-lang/luau](https://github.com/luau-lang/luau)。
- Luau 由 VISE 运行环境提供，本仓库不重新分发 Luau 二进制文件。

### Windows、MSVC、Windows SDK、.NET Framework 和 SQLite

这些是本机编译或运行环境提供的系统组件，不包含在本仓库和 Mod 发布包中，使用时遵循 Microsoft 或相应权利人的许可。

## 外部素材与平台

### GTAVI LocalizationPlus Translations

发布包中的歌名表根据[上游曲目资料](https://github.com/liusihang/GTAVI-LocalizationPlus-Translations/blob/eeeb9e0643c6c5707ad23f64087957829308f126/catalog/music/resource.json)构建，并随安装器和手动包提供。仓库不包含上游字幕包。

- `resource.json` SHA-256 `4f34826290a6fea5bd9cb2d1725a5d04f9ef163d66d12bfd63edff294022ca03`
- `song-titles.tsv` SHA-256 `3cf81e22734336d9a05e814508b427ec49a1a6e7f2d0d4f15d2f1decc59bb961`

简体中文译文和字幕时间轴由 [GTAVI LocalizationPlus Translations v1.5.0](https://github.com/liusihang/GTAVI-LocalizationPlus-Translations/releases/tag/v1.5.0) 项目提供。仓库和发布包均不包含上游原始字幕压缩包。维护者使用该压缩包生成运行时字幕库（`catalog.bin` 和 `catalog.version`）。安装器和手动包均内置该字幕库，玩家无需另行下载。社区原创译文按 CC BY-SA 4.0 共享。游戏对白、听写原文、歌词及名称等第三方内容仍归各自权利人管理，不在该许可范围内。详见上游 [`LICENSE-TRANSLATIONS.md`](https://github.com/liusihang/GTAVI-LocalizationPlus-Translations/blob/v1.5.0/LICENSE-TRANSLATIONS.md)。

### 游戏、启动器和用户字体

本项目不包含 GTA VI 游戏文件、音频、纹理、游戏字库或启动器文件。VODKA、LARP、GTA VI 以及其中的游戏资源属于各自权利人。Noto Sans SC 按上述 OFL 许可随 Mod 发布。用户导入的其他字体只保存在本机 Mod 目录，字体文件适用其原有授权。

## 代码与素材边界

MIT 许可只适用于本仓库中由 Leonida Cue 贡献者提供的源代码和文档。它不改变第三方项目、游戏文件、字幕译文或其他外部素材的原有授权，也不授予使用这些外部内容的额外权利。
