# 依赖与参考

## 运行与构建

- VODKA 提供的 VISE C ABI 和 Luau 运行环境分别负责插件回调和设置面板。构建时需要 VISE x64 SDK 头文件。
- [MinHook 1.3.4](https://github.com/TsudaKageyu/minhook/tree/c3fcafdc10146beb5919319d0683e44e3c30d537) 用于在当前游戏进程中观察音频处理。仓库包含所需的 x64 源码，见[原许可](../third_party/minhook/LICENSE.txt)。
- Windows SDK 和 MSVC 提供原生编译环境。手动录音使用 Windows 进程音频接口。

## 数据与工具

- 本机游戏资源提供音频目录和原生资源编号。运行时由 LeonidaCatalog.exe 使用 Windows 自带的 SQLite 和 .NET Framework 在本机建立索引。FishSub 1.7.9.5 的 GameSub 数据仅用于开发机核对旧索引。
- [GTAVI LocalizationPlus Translations](https://github.com/liusihang/GTAVI-LocalizationPlus-Translations) 的简体中文翻译包提供译文和时间轴。生成的数据库和索引留在本机。第三方素材的使用与分发遵循各自的授权。
- Python 用于旧索引对照和离线分析。Capstone 用于检查程序指令，Unicorn 用于合成对象测试，Lupa 用于面板检查，版本见[开发依赖](../requirements-dev.txt)。

## 设计参考

旧 Leonida Cue 提供字幕管理器提交及所有权核对的实现基础。VIper 的字幕签名用于核对本机游戏版本。当前运行不调用旧版语音识别 Worker。
