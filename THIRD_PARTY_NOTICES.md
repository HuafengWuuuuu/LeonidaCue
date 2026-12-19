# 第三方声明

Leonida Cue Native 的源代码由本项目贡献者以仓库根目录的 [MIT License](LICENSE) 发布。下列项目、运行环境和素材由其他权利人维护，适用各自的授权。

## 随仓库提供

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

简体中文译文和字幕时间轴由 [GTAVI LocalizationPlus Translations](https://github.com/liusihang/GTAVI-LocalizationPlus-Translations) 项目提供。字幕包由安装器从上游下载，也可由用户选择离线 ZIP。仓库和 Mod 发布包均不包含字幕包。请遵循上游的 [`LICENSE-TRANSLATIONS.md`](https://github.com/liusihang/GTAVI-LocalizationPlus-Translations/blob/main/LICENSE-TRANSLATIONS.md)。

### 游戏、启动器和系统字体

本项目不包含 GTA VI 游戏文件、音频、纹理、字库资源或启动器文件。VODKA、LARP、GTA VI 以及其中的游戏资源属于各自权利人。本项目只在运行时读取用户已经安装的游戏和启动器。自定义字幕优先使用用户系统中已有的 `Microsoft YaHei UI`，缺失时尝试 `Microsoft YaHei` 和 `Noto Sans SC`，不随项目分发字体文件。

## 代码与素材边界

MIT 许可只适用于本仓库中由 Leonida Cue 贡献者提供的源代码和文档。它不改变第三方项目、游戏文件、字幕译文或其他外部素材的原有授权，也不授予使用这些外部内容的额外权利。
