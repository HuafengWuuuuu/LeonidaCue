# Windows 构建、安装和验证

目标为 Windows x64、GTA VI 1.0.2.1、VODKA 及其 VISE x64 SDK。此项目使用与游戏版本有关的内存结构，其他版本需要重新验证。以下命令在源码根目录的 PowerShell 7 中执行。

普通玩家只需参考 [README](../README.md)。本页说明内部开发仓库，GameSub 和 Python 仅用于旧索引对照和离线测试。导出独立源码可使用 ./scripts/export.ps1，目标目录必须尚未存在。

## 1. 配置本机路径

项目目录名可以自选。若源码位于 LeonidaCue，所有本机文件应放在同级的 LeonidaCue.local。示例命令仅在没有本机配置时复制模板。

```powershell
$localRoot = (Get-Location).Path + '.local'
New-Item -ItemType Directory -Path $localRoot -Force | Out-Null
if (!(Test-Path -LiteralPath "$localRoot/paths.json")) {
    Copy-Item -LiteralPath paths.example.json -Destination "$localRoot/paths.json"
}
notepad "$localRoot/paths.json"
```

填写绝对路径。JSON 中的 Windows 路径可用正斜杠。

| 键 | 目录要求 |
| --- | --- |
| game | 包含 game_scarlett_master.exe、audio.rpf 和 data.rpf 的游戏目录 |
| app | 包含 vodka.exe、plugins 和 scripts 的启动器 app 目录 |
| vise | 包含 vise.h 的 SDK 头文件目录 |
| gameSub | 仅用于旧索引对照。包含 npc、radio、music 和 police/2026.12.8-communications 的 GameSub 资源目录 |
| translations | 存放上游原始 pack.zh-Hans.zip 的目录 |
| tools | 使用 VS x64 开发者终端时留空，便携工具链布局见编译脚本 |

## 2. 编译

使用带 MSVC C++20 工具集和 Windows SDK 的 x64 Developer PowerShell。已验证的本机工具链为 MSVC 14.44 和 Windows SDK 10.0.26100.0。编译产物位于同级 .local/build 下。

```powershell
./scripts/build.ps1 -PluginOnly
```

去掉 -PluginOnly 会同时编译 C++ 测试程序。只生成插件时也可以选择 CMake，需另行安装 CMake 3.20 以上版本。

```powershell
$cfg = Get-Content "$localRoot/paths.json" -Raw | ConvertFrom-Json
cmake -S . -B "$localRoot/cmake" -A x64 "-DVISE_DIR=$($cfg.vise)"
cmake --build "$localRoot/cmake" --config Release
New-Item -ItemType Directory -Force "$localRoot/build" | Out-Null
Copy-Item "$localRoot/cmake/Release/LeonidaAudioBridge.asi" "$localRoot/build/"
./scripts/helper.ps1
```

## 3. 生成本地字幕索引

在安装后的 app/plugins/LeonidaCue 中放入 v1.2.0 的 pack.zh-Hans.zip 即可。LeonidaCatalog.exe 由插件启动，首次生成 catalog.bin 和 catalog.version。无需准备旧索引。

### 可选的旧索引对照实验

以下步骤只用于开发机重建旧基准，输出不进入发行包。

1. 安装 Python 3.11 或更新版本，本地已用 Python 3.14 验证。准备与游戏版本匹配的 GameSub 数据，已验证的基础数据来自 FishSub 1.7.9.5。保留原有曲目、音轨、警务元数据及角色映射所需的基础库。仅下载简中翻译包不能代替这些数据。
2. 打开 [GTAVI LocalizationPlus Translations v1.2.0](https://github.com/liusihang/GTAVI-LocalizationPlus-Translations/releases/tag/v1.2.0)，选择 [pack.zh-Hans.zip](https://github.com/liusihang/GTAVI-LocalizationPlus-Translations/releases/download/v1.2.0/pack.zh-Hans.zip)。把文件放入 translations 指向的目录，无需自行解压。
3. 运行下列命令。脚本会校验发布文件的 SHA-256，在本机临时目录中只解压并读取四个指定的简中 SQLite 文件。处理结束后移除临时解压内容。其他版本或损坏的文件将被拒绝。

```powershell
./scripts/catalog.ps1
```

也可以直接指定文件，例如 `./scripts/catalog.ps1 -Pack "D:/Translations/pack.zh-Hans.zip"`。请勿提交压缩包、解压出的数据库、索引或测试录音。

首次运行创建 .local/leonida.sqlite。后续会复用该数据库、更新电台映射并重新生成 .local/build/catalog.bin。更换游戏或 GameSub 资源时请使用新工作目录重建，防止混入旧映射。适配新上游版本时需先验证结构和校验值。旧版开发者如仍使用六个工作包，可显式使用 -LegacyKits。

## 4. 检查和安装

退出游戏，确认没有其他字幕模块同时工作。先用只读参数查看目标位置。

```powershell
./scripts/install.ps1 -VerifyOnly
./scripts/install.ps1
```

安装脚本校验哈希，跳过内容相同的文件。管理以下五个文件，已有 INI 会保留，不打包启动器和游戏。

- plugins/LeonidaAudioBridge.asi
- plugins/LeonidaCue/LeonidaCatalog.exe
- plugins/LeonidaCue/LeonidaCue.ini
- plugins/LeonidaCue/MinHook-LICENSE.txt
- scripts/diagnostic.luau

安装前请确认最后一个脚本名没有被其他 Mod 占用。停用时在游戏退出后移出 ASI 和面板脚本即可。卸载时还可移出上述索引和许可。历史诊断和录音不会自动删除。

## 5. 开发测试

测试需要本机游戏和字幕资源。以下命令会建立额外的离线核对表，耗时和磁盘需求高于普通构建。

```powershell
python -m pip install -r requirements-dev.txt
./scripts/build.ps1
./scripts/catalog.ps1 -WithAuditTables
./scripts/test.ps1
```

已有 .local/build/replay080.txt 的开发者可追加 -Replay。采集分析工具另见 tools/capture.py 的 --help。测试数据、日志、数据库、调试符号和录音均不属于源码包。离线回归不能替代游戏内显示验收。
