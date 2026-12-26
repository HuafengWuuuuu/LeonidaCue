# 依赖与参考

**简体中文** · [English](DEPENDENCIES.en.md)

## 运行与构建

- VODKA 和 LARP 共用 [VISE](https://github.com/letilav0/VISE) 的 C ABI 和 Luau 运行环境分别负责插件回调和设置面板。构建时需要 VISE x64 SDK 头文件。
- [MinHook 1.3.4](https://github.com/TsudaKageyu/minhook/tree/c3fcafdc10146beb5919319d0683e44e3c30d537) 用于在当前游戏进程中观察音频处理。仓库包含所需的 x64 源码，见[原许可](../third_party/minhook/LICENSE.txt)。
- Windows SDK 和 MSVC 提供原生编译环境。本地索引工具使用 .NET Framework 4.8 和 Windows 自带的 SQLite。

## 数据与工具

- [GTAVI LocalizationPlus Translations v1.4.0](https://github.com/liusihang/GTAVI-LocalizationPlus-Translations/releases/tag/v1.4.0) 提供简体中文译文、原文和时间轴。安装器和手动包均内置同一份双语字幕库 `catalog.bin` 和校验文件 `catalog.version`。上游压缩包与中间数据库只用于本地构建，第三方内容的许可范围见[第三方声明](../THIRD_PARTY_NOTICES.md)。
- Python 3.11 及以上版本的标准库用于开发构建、源码导出和安装器测试。以下依赖仅用于离线分析和测试。Capstone 用于检查程序指令，Unicorn 用于合成对象测试，Lupa 用于面板检查，版本见[开发依赖](../requirements-dev.txt)。


完整授权边界和归属说明见 [THIRD_PARTY_NOTICES.md](../THIRD_PARTY_NOTICES.md)。
