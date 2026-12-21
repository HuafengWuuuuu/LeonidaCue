# 参与贡献

**简体中文** · [English](CONTRIBUTING.en.md)

感谢你为 Leonida Cue Native 提交问题、改进代码或补充文档。

## 开始之前

- 请先搜索已有的 Issue，避免重复提交。
- 请确认改动只使用本项目允许公开的源代码、脚本和文档。
- 不要提交游戏文件、字幕包、预生成索引、录音、诊断数据、个人路径或发布构建产物。
- 涉及第三方代码时，请在 `THIRD_PARTY_NOTICES.md` 和对应的 `third_party/` 许可文件中补充来源与许可信息。

## 本地构建

按[构建指南](docs/BUILD.md)准备 Python、MSVC、VISE SDK 和本机测试资源。把路径配置放在仓库旁的 `LeonidaCue.local/paths.json`，确保个人配置留在仓库外。

```cmd
python -m pip install -r requirements-dev.txt
python scripts/build.py
python scripts/catalog.py
python scripts/test.py --installer
```

游戏资源和字幕包只用于本地验证，不要放入 Git 提交或 Pull Request 附件。

## 提交改动

- 一个 Pull Request 尽量只解决一个问题。
- 描述改动目的、影响范围和已运行的测试。
- 修改安装器时，同时更新安装器测试。
- 修改运行时行为时，同时补充或更新离线单元测试。
- 保持公开文档面向玩家和贡献者，避免写入本机专用路径。

提交前运行 `git diff --check` 和相关测试。请在 Pull Request 中说明未能运行的检查。

## 反馈方式

Bug 报告请使用仓库的 Issue 模板。请附上启动器、游戏构建、VISE 版本、复现步骤和相关日志片段，并删除用户名、游戏路径及其他隐私信息。
