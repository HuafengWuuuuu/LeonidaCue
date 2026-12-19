# Leonida Cue Native 0.8.0 实机验证版

游戏 1.0.2.1，原 VODKA 0.7.5 + LARP 1816，VISE x64。仅适用于当前本机版本。字幕和轻量统计默认开启。F11 仍控制可选的全量诊断，普通字幕测试不用打开它。

## 运行时行为

1. VISE 游戏回调读取活动音源。普通语音需要原始目录头、首尾目录项、序号、流、长度、采样率和资源字节数一致，且同一实例的播放位置、累计样本和单声道解码环读头在相邻帧一致推进。预填充、暂停及失配不会独立触发字幕。
2. 玩家车载电台须同时满足车辆、电台管理器、当前台和声音控制编号一致。0x25 目录比对流、样本数、采样率、声道数。歌曲还核对原生曲目号并用电台的进度选歌词。0x02 短插播使用自己的采样位置。节目与歌曲重叠时节目优先。
3. 游戏原生显示或等待中的字幕优先，其次是警务库、路人、节目、歌词。单次最多显示一条 Mod 字幕。遇原生字幕，语音跳过当前句，背景节目按新位置恢复，同文不恢复。只撤销核对为本插件所有的记录。按实际剩余时间提交，剩余不足 30 毫秒跳过。歌词格式为 ♪ 译文 ♪，不加歌名。模糊身份采用通称，同一资源对应多种字幕时跳过。
4. 通过原生字幕管理器提交文字。以当前显示列表出现同一编号且活动记录中的 UTF-8 文本一致为确认条件。可核验游戏管理器的显示状态，不能验证最终画面上的字体、遮挡、颜色或玩家目视感受。若原生字幕晚于 Mod 出现，可能短暂抢先显示，检测到时撤回。本版没有把未验证的上层语音请求当作播放证明。
5. 不做最终音量筛选，部分很远的语音可能出现。未接入车外电台、视频、缺少唯一映射的任务剪辑和其他未验证的播放路径。警务库包含部分现场语音。只有库分类证据时使用通称，不能将全库等同于警频。

## 构建和安装

在本机项目根目录用 PowerShell 执行。先按 README 生成已有的 leonida.sqlite 映射表。离线工具使用本机游戏音频目录及 GameSub 资源。build080.py 路径常量 D、F 以及 radio_map.py 中的音频路径对应本机目录。六份本机翻译包来自 [GTAVI LocalizationPlus Translations](https://github.com/liusihang/GTAVI-LocalizationPlus-Translations)，包含 npc、radio、music、police_unified、police_unified.mile-zero、police_unified.coverage-20261211。仅处理 translate 行，优先非空 translation，否则读 reference_zh_hans。原版字幕库、游戏资源和旧识别程序均不修改。构建产物只保留在本机。

```powershell
python -X utf8 build080.py
./build080.ps1
./build/test080.exe
./build/test_priority.exe
./build/test_mix.exe
python test_voice.py
python test_capture.py
# 原程序测试需要本机 capstone 和 build/emulator 目录中的 Unicorn
python -m unittest discover
# 退出游戏后安装
./install.ps1
```

安装仅覆盖 plugins/LeonidaAudioBridge.asi、scripts/diagnostic.luau 和 plugins/LeonidaCue/catalog.bin。安装脚本核对哈希。运行时不需要 Python，不读麦克风，不存音频，不加载任何指纹引擎。停用时先退出游戏，将 ASI 与 Luau 文件移出相应目录即可，二进制索引可保留。旧版语音识别插件应继续禁用。

## 测试数据

默认在 app/leonida-diagnostics 生成独立的 LC080-*.tsv，每次事件刷新，单文件约 16 MiB 上限。记录相对时间、实例句子编号、库类别、资源 ID、字幕行索引、原始区间、当前位置、台和曲目号、显示句柄。不保存字幕正文。playing 行的 cue 是该音源的首行索引，handle 是节点号，value 是行数。仅限本机。通过 python report080.py 读最新文件，或在后面指定文件路径。

| 事件 | 含义 |
|---|---|
| ready / manager_bound | 索引加载成功 / 原程序签名核对成功 |
| playing / candidate | 匹配播放证据 / 当前位置有字幕 |
| native_priority / other_cue_priority | 原生字幕或另一个更高优先级候选占用 |
| submitted / visible | 已交给游戏 / 显示编号和文本吻合 |
| retired / not_confirmed | 已确认后结束 / 结束时仍未得到显示确认 |
| scans_us / peak_us | 约五秒内的采样次数和总耗时 / 池读取失败次数和最大耗时 |
| sources_matched / advances_lines | 读到与匹配的帧数 / 有进度的帧数和新候选数 |

可以对已有 0.7.2 会话执行 python replay080.py <会话目录> 和 ./build/test080.exe replay。依赖已生成的 analysis-073/source_selection.csv。只在已解析的对象上重建关键字段，电台用每帧状态。历史 2026-12-15_22-00-45_974 缺少正常结束标记，使用可恢复数据，得到警务库 73、路人 15、电台插播 1、歌词 49 条不同候选。它们是进入显示仲裁前的不同字幕行，不代表全部播放次数、全游戏覆盖率或真实上屏数。测试程序以合成队列验证读回，并在编译测试时替代原生创建、删除调用。正式 ASI 使用实际游戏函数。

## 依赖与参考

VISE C ABI 提供入口与游戏回调，Luau 用于可选诊断面板。现有 FishSub / GameSub 提供本地资源映射与角色元数据，新版翻译包提供正文和时间轴。旧 Leonida Cue 的原生管理器提交和所有权核对代码已移植到 dialogue080.hpp，不启动旧 Worker。测试中的 Unicorn、Capstone 只用于本机离线验证。
