# Leonida Cue Native 0.7.3 · 续查入口

## 不变的要求

- 项目 C:\Users\Admin\Documents\LeonidaCue，主分支。先看 git status 和 git log。用户目标附件 C:\Users\Admin\.codex\attachments\ac2b6c3a-4c93-436f-9cbf-c07b6b51c458\pasted-text-1.txt 是完整交付清单，不能用本页替代。
- 最新优先级为**先把游戏原生逻辑查清，再分析 Mod 采集记录**。当前阶段只用原始程序、原始资源、静态调用和隔离的合成对象测试。Mod 源码和日志都不能用于证明游戏逻辑。各阶段及时更新本页，详细证据放 NATIVE-073.md。上下文压缩后从这里续查。
- 保留 VODKA 0.7.5 水面版、配置、防蓝屏参数、缓存及其他 Mod。不录音、不启用指纹或正式字幕。游戏内有效音量到游戏输出为止，排除 Windows 和外设。门限校准在字幕接入后。
- 原生调查结束再对照 0.7.2 旧会话。历史数据为 E:\Game\vodka-win64-070-1816\app\leonida-diagnostics\2026-12-15_22-00-45_974，仅恢复完整前缀，不覆盖原始数据。旧报告 OFFLINE-073.md、SESSION-072.md 仅在回放阶段使用。离线工作尽量做尽，再按剩余证据缺口合并一次针对性纯 Mod 实机验证。当前无须启动游戏。

## 复现环境

本机程序 E:\Game\Grand Theft Auto VI\game_scarlett_master.exe，版本 1.0.2.1，SHA-256 与 audio_index.py 一致。镜像只读，离线模拟使用 build/emulator 下的 Unicorn。只导出音频关系、字段和证据，不提交游戏镜像或采集数据。

~~~powershell
Set-Location "$HOME/Documents/LeonidaCue"
$env:PYTHONPATH="$HOME/Documents/Codex/2026-12-12/gta-vodka-xbox/work/fishsub-direct-prototype/analysis-tools"
python audio_index.py build/control073
python test_control_logic.py
python test_radio_logic.py
~~~

## 进度与恢复点

- 基线 1d224c4。原生索引与独立合成测试已建立，范围及证据见 NATIVE-073.md。核心链为混音轮次 6d8da0、控制对象 17e1b90、调度 43a71a0、处理分支 4e37e50。已复现未绑定首输出仍可更新计数的算术路径。+45e 是槽号，不能充当代次。
- 本轮未运行 Mod 数据回放。优先补全命令生成端、控制对象到节点引用、播放/预填充/结束条件。电台从 245d970 → 50e55f0 → 219b80 及 392ca0 的四个调用点继续。逐项推进人物与警频、资源、空间混音、原生字幕、对照音效，再进行历史验证。
- 记录 A 为原程序加独立验证，B 为静态控制流，C 为仅实测相关，D 为缺失。部分分支模拟不能证明真实调用场景。没有完成全链路前保留目标。
