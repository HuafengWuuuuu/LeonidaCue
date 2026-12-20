# 第三方声明

Leonida Cue Native 的源代码由本项目贡献者以仓库根目录的 [MIT License](LICENSE) 发布。下列项目、运行环境和素材由其他权利人维护，适用各自的授权。

## 随仓库提供

### 简体中文艺术字体

安装器在安装时从以下官方发布地址下载两款未经修改的字体，并在 Mod 目录中保存各自的 SIL Open Font License 1.1 原文，供自定义字幕使用。字体文件不嵌入安装器二进制。

- [霞鹜文楷 GB 轻便版](https://github.com/lxgw/LxgwWenkaiGB-Lite) · Copyright 2024–2026 LXGW, 2020 The Klee Project Authors · [授权文本](third_party/fonts/LXGWWenKaiGBLite-OFL.txt)
- [寒蝉圆黑体](https://github.com/Warren2060/ChillRoundGothic) · Copyright 2023 The ChillRoundGothic Project Authors · [授权文本](third_party/fonts/ChillRoundGothic-OFL.txt)

### MinHook

- 用途：观察游戏音频处理函数。
- 版本：1.3.4，源码位于 [`third_party/minhook`](third_party/minhook)。
- 授权：BSD 2-Clause，完整文本见 [`third_party/minhook/LICENSE.txt`](third_party/minhook/LICENSE.txt)。
- 上游项目：[TsudaKageyu/MinHook](https://github.com/TsudaKageyu/minhook)。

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

安装器根据[上游曲目资料](https://github.com/liusihang/GTAVI-LocalizationPlus-Translations/blob/d671aac3bab43d956263611add5200e161d666d8/catalog/music/resource.json)在本地生成歌名索引。仓库和安装包均不附带该索引。

简体中文译文和字幕时间轴由 [GTAVI LocalizationPlus Translations](https://github.com/liusihang/GTAVI-LocalizationPlus-Translations) 项目提供。字幕包由安装器从上游下载，也可由用户选择离线 ZIP。仓库和 Mod 发布包均不包含字幕包。请遵循上游的 [`LICENSE-TRANSLATIONS.md`](https://github.com/liusihang/GTAVI-LocalizationPlus-Translations/blob/main/LICENSE-TRANSLATIONS.md)。

### 游戏、启动器和系统字体

本项目不包含 GTA VI 游戏文件、音频、纹理、游戏字库或启动器文件。VODKA、LARP、GTA VI 以及其中的游戏资源属于各自权利人。MiSans、微软雅黑和宋体由用户本机提供，项目不分发这些系统字体。MiSans 的使用请遵守其官方字体许可并保留相应署名。用户导入的字体只保存在本机，适用其原有授权。

MiSans 官方信息：[MiSans 字体下载与授权说明](https://hyperos.mi.com/font/zh/download)。微软字体信息：[Microsoft YaHei](https://learn.microsoft.com/en-us/typography/font-list/microsoft-yahei) 和 [SimSun](https://learn.microsoft.com/en-us/typography/font-list/simsun)。这两款字体没有当前可用的独立官方字体包，安装器只在本机已有时自动复制，不从第三方镜像下载。

## 代码与素材边界

MIT 许可只适用于本仓库中由 Leonida Cue 贡献者提供的源代码和文档。它不改变第三方项目、游戏文件、字幕译文或其他外部素材的原有授权，也不授予使用这些外部内容的额外权利。
