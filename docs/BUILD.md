# Windows 构建、安装和验证

**简体中文** · [English](BUILD.en.md)

玩家可以直接用安装器，见 [README](../README.md)。开发者需要 Python 3.11 或更高版本、Visual Studio 2022 的 MSVC C++20 工具、Windows SDK、.NET Framework 4.8 和含 `vise.h` 的 VISE x64 SDK。请在 **x64 Native Tools Command Prompt for VS 2022** 中从源码根目录执行命令。

使用 VISE 1.3.0 Windows x64 SDK（ABI 1.11）构建。插件仍以 ABI 1.5 为宿主接口最低要求。HUD 每帧优先使用 ABI 1.10 的官方 Canvas 接口，也支持通过旧版 UI bridge 绘制。`test_runner` 覆盖旧版接口、当前 SDK 和尺寸不足的宿主表。`test_layout` 覆盖 Canvas 后端选择、HUD 禁用、恢复和空闲后的首次绘制。

## 独立源码包

如果源码包根目录有 `build.py`，只需一条命令。请把示例目录替换为实际的 SDK 路径。

```cmd
python build.py --vise "D:\VISE\include"
```

生成的安装器位于 `build/LeonidaInstaller.exe`，可手动部署的目录位于 `build/app/`。下文的测试和导出命令适用于完整 Git 仓库。

## 开发仓库

插件和安装器构建使用已经准备好的版本绑定映射表和歌名表。游戏目录和字幕资源仅用于维护者生成新的版本映射表。

```cmd
python scripts/build.py --plugin-only --vise "D:\VISE\include"
```

构建输出位于仓库旁的 `<仓库名>.local/build/`。如仓库名为 `LeonidaCue`，可将 `paths.example.json` 复制为同级目录中的 `LeonidaCue.local/paths.json`。保留已有配置，按需填写绝对路径。配置 `vise` 后即可省略 `--vise`。

| 键 | 目录要求 |
| --- | --- |
| app | 含 `vise_core.dll`、VISE 配置和 Luau 插件的运行目录 |
| vise | 包含 vise.h 的 SDK 头文件目录 |
| catalog | 可选的本地构建目录。发布构建需要其中的 `catalog.bin` 和 `catalog.version` |
| song-titles.tsv | 由 `scripts/song_titles.py` 生成的公开歌名表，安装器和手动包共用 |

## 本地测试

回归测试针对 Windows x64、VISE 前置和预构建映射表。安装器测试在临时目录里模拟 DLL-first 发现、安装、卸载和回滚。

```cmd
python -m pip install -r requirements-dev.txt
python scripts/build.py
python scripts/test.py --installer
```

维护者可以使用本机游戏资源生成新的版本映射表。该步骤需要原始字幕包和游戏目录。

```cmd
python scripts/catalog.py
```

歌名表使用固定版本的上游公开曲目元数据生成。安装器和手动包共用同一份 `song-titles.tsv`。

```cmd
python scripts/song_titles.py
```

发布构建完成后，使用以下命令从 `build/app` 生成手动包。

```cmd
python scripts/package_manual.py --output "..\LeonidaCue.local\release\LeonidaCue-manual.zip"
```

- `--replay` 额外读取本机构建目录里的 `replay.txt`。
- 数据对照使用 `gameSub` 目录下的 `music/tracks.sqlite` 和 `radio/tracks.sqlite`。运行环境未配置数据库时，使用 `--allow-missing-tracks` 完成其余回归检查；数据库损坏或断言失败会报告具体原因。

## 安装检查、卸载与回滚

退出游戏后，先列出启动器，再指定目标目录进行只读检查。示例中的路径需要替换为实际运行目录。

```cmd
python scripts/install.py --list
python scripts/install.py --target "D:\Games\VODKA\app" --verify-only
```

确认目标无误后去掉 `--verify-only` 即可安装。改为 `--uninstall` 可卸载并保留设置，`--rollback` 可回退上一次操作。省略 `--target` 时优先使用配置中的 `app`。安装器只需要 VISE 目录或其中的 `vise_core.dll`，并在写入前校验目标和安装文件。

## 导出源码

运行 `python scripts/export.py --staging` 创建独立的临时源码目录。正式导出时使用 `python scripts/export.py --version X.Y.Z` 指定版本，目标为 `<仓库名>.local/release/LeonidaCue-X.Y.Z`。发布构建使用受控构建目录中的预构建映射表和歌名表。

只需用 CMake 编译 ASI 时，可安装 CMake 3.20 或更高版本并执行以下命令。

```cmd
cmake -S . -B build/cmake -A x64 "-DVISE_DIR=D:\VISE\include"
cmake --build build/cmake --config Release
```

## 双语字幕库

运行 `python scripts/catalog.py --pack <pack.zh-Hans.zip>` 时，生成器将同一行的中文和原文写入一份 `catalog.bin`。文件保留原中文布局，尾部依次为原文、每行起始位置及终点、原文字节数、行数和 `LCORG02` 标记。配套 `catalog.version` 校验整个文件。旧库仍可显示中文。

用 `python scripts/originals.py <catalog.bin> <四份 SQLite 所在目录>` 逐行核对两种文本、音频 ID 和时间轴。原文不在上游译文许可范围内，含第三方原文的构建对外分发前须另行核实权限。
