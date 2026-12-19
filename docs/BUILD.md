# Windows 构建、安装和验证

目标为 Windows x64、GTA VI 1.0.2.1、VODKA 或 LARP，以及 VISE x64 SDK。此项目使用与游戏版本有关的内存结构，其他版本需要重新验证。以下命令在源码根目录的 PowerShell 7 中执行。

安装和游戏内操作见 [README](../README.md)。本页介绍开发仓库的构建和测试。运行 `./scripts/export.ps1` 可导出独立源码，目标目录必须尚未存在。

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
| app | 含 vodka.exe 或 larp.exe 且已安装 VISE 与 Luau 的运行目录 |
| vise | 包含 vise.h 的 SDK 头文件目录 |
| pack | 测试用 `pack.zh-Hans.zip` 的完整路径。留空时使用已安装的字幕包 |

## 2. 编译

使用带 MSVC C++20 工具集和 Windows SDK 的 x64 Developer PowerShell。编译产物位于同级 .local/build 下。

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

## 3. 检查和安装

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
- plugins/LeonidaCue/LICENSE.txt
- plugins/LeonidaCue/THIRD_PARTY_NOTICES.md
- scripts/diagnostic.luau

按 [README](../README.md) 放好字幕包。首次启动时，`LeonidaCatalog.exe` 会在插件目录生成本地索引。停用时退出游戏并移出 ASI 和面板脚本即可。

## 4. 开发测试

测试需要本机游戏和上游字幕包。运行 `scripts/catalog.ps1` 会在开发目录中调用与插件相同的 `LeonidaCatalog.exe`，校验索引后将结果放在 `.local/build/` 下，供回放和回归测试读取。

```powershell
python -m pip install -r requirements-dev.txt
./scripts/build.ps1
./scripts/catalog.ps1
./scripts/test.ps1
```

本地有回放数据时，可运行 `./scripts/test.ps1 -Replay`。源码包不包含测试数据、字幕包或索引。
