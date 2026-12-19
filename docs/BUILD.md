# Windows 构建、安装和验证

玩家可以直接用安装器，见 [README](../README.md)。开发者需要 Python 3.11 或更高版本、Visual Studio 2022 的 MSVC C++20 工具、Windows SDK、.NET Framework 4.8 和含 `vise.h` 的 VISE x64 SDK。请在 **x64 Native Tools Command Prompt for VS 2022** 中从源码根目录执行命令。

## 独立源码包

如果源码包根目录有 `build.py`，只需一条命令。请把示例目录替换为实际的 SDK 路径。

```cmd
python build.py --vise "D:\VISE\include"
```

生成的安装器位于 `build/LeonidaInstaller.exe`，可手动部署的目录位于 `build/app/`。下文的测试和导出命令适用于完整 Git 仓库。

## 开发仓库

只编译插件、索引工具和安装器时，无需游戏数据和字幕包。

```cmd
python scripts/build.py --plugin-only --vise "D:\VISE\include"
```

构建输出位于仓库旁的 `<仓库名>.local/build/`。如仓库名为 `LeonidaCue`，可将 `paths.example.json` 复制为同级目录中的 `LeonidaCue.local/paths.json`。保留已有配置，按需填写绝对路径。配置 `vise` 后即可省略 `--vise`。

| 键 | 目录要求 |
| --- | --- |
| game | 包含 game_scarlett_master.exe、audio.rpf 和 data.rpf 的游戏目录 |
| app | 含 vodka.exe 或 larp.exe 且已安装 VISE 与 Luau 的运行目录 |
| vise | 包含 vise.h 的 SDK 头文件目录 |
| pack | 测试用 `pack.zh-Hans.zip` 的完整路径。留空时使用已安装的字幕包 |

## 本地测试

回归测试针对 Windows x64、游戏 1.0.2.1、VODKA 或 LARP 以及 VISE。测试依赖本机游戏和上游字幕包。安装器测试在临时目录里模拟升级和回滚。

```cmd
python -m pip install -r requirements-dev.txt
python scripts/build.py
python scripts/catalog.py
python scripts/test.py --installer
```

- `--replay` 额外读取本机构建目录里的 `replay.txt`。
- 历史数据对照需要本机配置 `gameSub` 对应目录下的 `music/tracks.sqlite` 和 `radio/tracks.sqlite`。缺少这两个文件时，可加 `--allow-missing-tracks` 显式跳过依赖它们的对照。数据库损坏或断言失败仍会报错。

## 安装检查、卸载与回滚

退出游戏后，先列出启动器，再指定目标目录进行只读检查。示例中的路径需要替换为实际运行目录。

```cmd
python scripts/install.py --list
python scripts/install.py --target "D:\Games\VODKA\app" --verify-only
```

确认目标无误后去掉 `--verify-only` 即可安装并生成映射表。改为 `--uninstall` 可卸载并保留设置，`--rollback` 可回退上一次操作。省略 `--target` 时优先使用配置中的 `app`。可用 `--pack` 指定本地原始字幕包。安装器保留已有设置，并在写入前校验目标和安装文件。

## 导出源码

运行 `python scripts/export.py --staging` 创建独立的临时源码目录。正式导出时使用 `python scripts/export.py --version X.Y.Z` 指定版本，目标为 `<仓库名>.local/release/LeonidaCue-X.Y.Z`。已有目录不会被覆盖。导出内容不含测试数据、游戏文件、字幕包或索引。

只需用 CMake 编译 ASI 时，可安装 CMake 3.20 或更高版本并执行以下命令。

```cmd
cmake -S . -B build/cmake -A x64 "-DVISE_DIR=D:\VISE\include"
cmake --build build/cmake --config Release
```
