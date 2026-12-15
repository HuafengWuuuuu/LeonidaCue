# Leonida Cue Native

面向 GTA VI 1.0.2.1、VISE 和 VODKA 0.7.5 + LARP 1816 的独立诊断插件。当前版本 0.7.2 默认关闭诊断。进入可操作场景按 F11 开始，保持面板打开，再按一次停止。不录音，不提交字幕。历史版本章节中的开关描述仅适用于对应版本。

参见 [0.7.2 采集操作、二进制格式、证据边界及离线回放](CAPTURE-072.md) 和 [0.7.1 音频管理调查](INVESTIGATION-071.md)。采集完成后等待面板显示 saved。每次会话写入 app/leonida-diagnostics，不自动清理。参见 [首次实机结果及异常退出恢复](SESSION-072.md)。

## 0.7.3 离线分析

[四字段资源匹配、玩家电台筛选和本机复核报告](OFFLINE-073.md)。游戏内继续使用 0.7.2 采集版。下一步接入字幕，最终可听性验证延后。

## 构建和运行

使用 x64 MSVC 开发环境，VISE_DIR 指向 vise.h 所在目录。

```powershell
cmake -S . -B build -A x64 -DVISE_DIR="$env:VISE_DIR"
cmake --build build --config Release
Copy-Item build/Release/LeonidaAudioBridge.asi .
# 也可直接编译
cl.exe /std:c++20 /EHsc /O2 /MT /LD /I "$env:VISE_DIR" bridge.cpp /link /OUT:LeonidaAudioBridge.asi
# 退出游戏和启动器后，只更新 Mod
./install.ps1
python convert.py E:\Game\FishSub-v1.7.9.5-win64\GameSub
$s = (Get-ChildItem E:\Game\vodka-win64-070-1816\app\leonida-diagnostics -Directory | Sort-Object Name -Descending | Select-Object -First 1).FullName
python capture.py verify $s
python capture.py analyze $s
```

转换脚本要求离线单实例，Python 3.11 或更新。输出 leonida.sqlite。分析器按当前资源版本核对固定数量。运行游戏无需 Python。使用原有启动修复版.cmd。停用采集按 F11 即可。彻底停用时退出游戏，将 LeonidaAudioBridge.asi 和 diagnostic.luau 移出插件和脚本目录。需要回到 0.7.1 时用提交 c85661c 的源码重新编译并配套替换两个文件，旧指纹插件继续保持禁用。

## 历史版本诊断事件（以下兼容性说明仅供旧版日志参考）

leonida.bridge.status 每 125 ms 至多发布一次，时间为系统启动后毫秒数。station 是玩家电台哈希，track 是以该哈希为参数的曲目查询结果。posBits 和 durBits 保存原始浮点位，单位及参数含义需实机核对。playerContext、playerLast 只查询玩家角色。wanted 是通缉等级，visible 是原生字幕管理器显示向量元素数，-1 表示不可用。line 是会话 0 的查询结果。errors 是本轮调用失败数。数据写入本机 leonida.log。没有附近人物枚举、警频资产回调、视频时钟或字幕提交，禁止把观测值直接视为播放证据。

## 依赖

VISE C ABI、Luau 和 VODKA 1816 水面修复版提供运行环境。FishSub 1.7.9.5 中的 Veyra-LocalizationPlus v2.2.5.2 提供资源。只导出元数据与字幕，不运行声音识别。旧 Leonida Cue 提供已知管理器布局参考。仓库不分发第三方资源。


## 1.0.2.1 本机资源映射

执行 convert.py 后，从仓库根目录依次运行以下命令。使用本机游戏原始资源，不上传音频。检查脚本读取原有 1816 实机日志。

    python radio_map.py E:\Game\FishSub-v1.7.9.5-win64\GameSub
    python police_map.py
    python check_maps.py

radio_map.py 读取 audio.rpf 中 0x74e000 的曲目表，经声音哈希引用 0xb02000 的声音表。表内既有压缩块也有原样存储的块。此实现仅适配当前资源布局，使用 798 个已知歌曲哈希和时长校验。radio_track 保存 track、id、ms、sound、bank、wave。运行时曲目键取录音 ID，时间使用当前播放位置，不要按墙钟累加。尚未验证短语音与视频的播放映射。

police_map.py 从 ADAT 目录导出实际绝对位置区间。at_position 仅接受已知属于 audio.rpf 的位置。lookup 对单一解码流从头连续最多 16 包、首个 2048 字节块内完整包进行长度还原和字节复核，不能混合播放实例。两者只确认资源身份。播放时仍须另取输出侧消费事件、时间与停止状态，不能由文件读取、解码、通缉或队列触发字幕。0.4 增加了下文的只读混音诊断。

## 语音资源验证

在 police_map.py 之后运行 python speech_map.py 并传入 GameSub 目录，再执行 python test_speech.py 和 python playback_gate.py。后者是离线合成契约测试，尚未接入游戏。context 采用游戏返回的最终哈希，不能将其等同于音频资产。

本机游戏 1.0.2.1 静态核对结果。当前语音上下文来自活动语音对象，最近一次语音来自历史字段。两者均对内部上下文编号做最终混合。通用语音状态位和上下文不能给出 take 或采样位置。警频取消接口遍历报告队列，队列没有证明实际播放。

游戏音频提交函数在传给 XApuEnqueueCommand 前跳过长度字段两字节，提交最多 960 帧，结果从 XApuDequeueResult 取回。这只能定位解码器侧。禁止将该计数当作实际播放进度。需要独立的、与同一语音实例关联的源采样消费位置，静音、暂停、停止及实例代次必须可区分。0.4 已接入候选数据源，实机覆盖及输出端仍待验证。

## 0.4 只读混音诊断

仅支持本机 1.0.2.1。F11 首次按下后激活，后续 F11 只切换窗口。原有状态写入 leonida.log，混音观测另写入同目录的 leonida-voices.log。诊断不发送字幕、不读取 PCM、不启动旧识别引擎、不改动游戏代码。只在 VISE tick 上读取当前进程，目标间隔 25 ms，每次最多检查 512 个音源。进程内结构并发更新，读前后不一致的样本跳过。lost 表示本轮丢失观测，不能直接当作停止事件。短于采样间隔的声音可能漏掉。

### 本机构建的证据

下列地址均为游戏模块 RVA，符号名为本项目描述。

- 43a6790 初始化对象池，4da9610 通过编号和步长定位对象。4eef370 写入类型和活动位，类型 1 由 7d7c0 设置虚表。4f2a520 遍历本次混音组，96370 传递音源及增益。
- 4ee8580 从音源描述符取资源包槽及包内序号，4ee85e0 经当前包槽取目录，4ee8620 读取低 29 位流编号。4f133f0 确认流表后的分块目录。只接受小端 ADAT、命中本机已知目录键且包内序号、流号、格式、采样率、长度、数据块大小一致的记录。40 字节键在两个库所涉及的 1696 个包内唯一，未证明所有其他游戏包均无碰撞。
- 4f5f2f0 预填充走虚表 +28 和 +58。4e646a0 更新写头、可用量。524edb 至 524f16 通过虚表 +50 调用 4d9fae0 和 4d9fb20，读取量受可用量限制，进度仍可按请求量增加。525c08 检查增益，526325 保存当前增益。4ef17e0 取当前槽 +18 与 +1c 之和访问片段数据。诊断位置按该和除以资源采样率估算，仅在当前槽速率相符时标记消费。
- consume 要求同一轮连续观测到同一实例、活动、已过预填充、混音时钟前进、非零正增益、合理的采样增量及等量的单声道 PCM 读头位移。两次观测之间的完整回绕、快速复用、下游总线静音及设备延迟仍可能影响判断。该标记只用于诊断，不能保证玩家听到。不得用通缉、语音上下文、解码完成或预加载事件发送字幕。
- 本机逐条核对警频 1114087 个资源别名，其中 1066527 个为 32000 Hz，47560 个为 48000 Hz。路人 35485 个为 48000 Hz。517 个共用片段保留两个库的候选，由后续播放来源证据区分。诊断不推断说话人。

### 离线复核

在仓库目录执行。已有 police_asset 和 npc_asset 表为前提。Unicorn 仅用于离线指令测试，不随 Mod 安装。原始目录和代码直接从用户本机读取。

    python voice_map.py
    python -m pip install --target build/emulator unicorn==2.1.4
    python test_native.py
    cl.exe /std:c++20 /utf-8 /O2 /MT /EHsc /Fobuild\test_voice.obj /Fe:build\test_voice.exe test_voice.cpp
    python test_voice.py
    python voice_map.py E:\Game\vodka-win64-070-1816\app\leonida-voices.log

test_native.py 在隔离的 x64 模拟器内运行本机游戏函数片段。使用 3 个真实目录的 5616 条流记录和模拟对象。预填充分支执行到虚调用前，再以指定字节数调用原始写入函数，未运行 XApu 或完整音频线程。test_voice.py 将真实目录和合成状态交给与 ASI 相同的 C++ 采集、判别和日志代码。运行时对象布局、实际通道覆盖、暂停、切换和可听性仍需实机核对。日志中的 voice 是诊断会话内的临时观察编号。

## 0.5 独立音源与本机验证

0.4 的扫描范围只包含类型 1 的分层混音节点。2026-12-15 首次实机日志中该路径捕获的压缩音源没有通过 Opus 检查。现场只读检查发现类型 0 节点直接持有 Opus 解码器。0.5 增加了这条路径，保留类型 1 的诊断。仅更新 Mod，不更换启动器。

- 游戏 1.0.2.1 的类型 0 虚表为 65f4e20，渲染入口 34eb0。节点 +60 为解码器，+68 和 +6a 为包槽和包内序号，+70 指向格式块。节点 +bc 的采样率与格式块交叉核对，+e0 为数据块大小。0.4 中类型 1 的 +26 不能用于推算类型 0 的时钟。
- 3503b 调用解码填充。352f7 或 35362 调用读取，随后 4e38600 分别更新累计计数 +40 和当前位置 +ac。单声道 read 需要两次同一实例采样同时满足这两项等量增加、读头模环长推进两倍字节数、状态可用和采样间隔合理。首次看见、无解码器、跳转及停滞均不发出 read。gain 为 null 表示该路径未验证最终输出增益。
- 90 秒实机观察通过独立只读测试程序运行同一份 C++ 扫描及判别逻辑，游戏内当时仍为 0.4。用 python voice_map.py build/leonida-voices.log 可复查保留的本机记录。不是安装后 0.5 ASI 的运行验收。
- 共 35 个不同资源键有 read 证据。12 个唯一警频库 ID 和 2 个唯一路人库 ID 对应字幕。另 14 个的流号、长度、采样率及大小与目录一致，但两个字幕映射表在该音频偏移均无记录。7 个不在当前目录键集合中。其余 8 个已映射候选 ID 无 read 证据。102 个无解码器的观察实例中有 23 个出现位置增加。无解码器可能涉及预加载或虚拟播放，不能仅凭该状态断定是哪一种。
- audio_77780000_05720c38 在 32000 Hz 下先出现位置 0 的无解码器记录，297 ms 后首次 read 时位于 2474 采样，约 77 ms。audio_4c3ff0000_04f5c0aa 在 48000 Hz 下首次 read 位于 5008 采样，约 104 ms，字幕库有两段时间区间。源进度不能等同于字幕显示延迟。警频库同时包含现场喊话，归库不能直接判定声源通道。
- 仍待确认下游静音、游戏暂停、快速复用、共享片段的声源和字幕去重。没有开启自动字幕提交。

## 0.6 资源核对与原生优先规则

在仓库目录执行 python audit_session.py，使用本机 build/leonida-voices.log 的独立音源 read 记录。脚本按 4096 字节对齐枚举 audio.rpf 内格式标志为 2 的小端目录，扫描可能读入大量文件页。session-audit.csv 为本次 90 秒日志的 35 个唯一资源键核对结果。按 40 字节目录字段及包内序号定位，复核流号、采样数、采样率和字节数。对无映射记录查四个原始字幕库的音频 ID、警频别名和已索引语音的完整压缩数据副本。没有检查其他语言包或游戏原生文本表。首次排查使用相同扫描函数产生的本机目录缓存。脚本不会重建原有索引，也不采用近似音频识别。

警频库的 12 条中，只有 verified_event 且带 DispatchEvent 事件条目的 4 条有明确调度证据。另 8 条为 unlinked_resource_subtitle。离线分类不由台词、采样率、通缉状态或警频库归属推断现场和无线电。21 条缺失资源不显示。没有证据说明这些资源全是对白。

0.6 在诊断日志记录游戏独立音源的控制编号、通道字段、暂停状态及原生显示和待处理数量。编号可能复用，不能直接用作声源标签。34fbd、34fd9 是暂停检查，4e385a0 返回的 +450 参与推进量计算，不能作为音量。未测得独立音源经距离衰减、遮挡和最终混音后的电平。read 只表示消费。没有启动字幕提交或录音。

native_priority.hpp 读取原生显示 ID 和等待队列，可排除本插件拥有的句柄。根据 2a91b50 及 1bd1f0 的字符串布局尝试读取文本，日志只写去重字符串数量。原生文本可能是本地化键。CueGate 对每次播放的每条时间区间独立使用，完全相同文本跳过，冲突不明的前景语音整句跳过，背景节目只在原区间内恢复。可听性未知时调用方必须传 false。诊断版接入原生观测，判定器仅做离线测试，正式渲染集成和实机验收仍待完成。

    cl.exe /std:c++20 /utf-8 /O2 /MT /EHsc /Fobuild\test_priority.obj /Fe:build\test_priority.exe test_priority.cpp
    ./build/test_priority.exe

## 0.7 语音通路与电平诊断

1.0.2.1 的 0x5cb2830 注册 ScannerPos、ScannerFE、Speech 和 Radio。0xb99f80 中 ScannerPos 有听者距离平方与半径平方检查，仅决定该分支是否创建声音。Speech 只确认普通语音，警员身份还需要单独证据。Radio 不作为警频证据。SpchDsp 可能间接进入其他通路，无法确认直连时保留未知。

F11 开启后，消费中的独立音源按节点、解码器、条目和输出缓冲交叉核对混音输入。0x4dcd260 写入历史环，0x4dcc8f0 处理发送。插件临时读取最近 256 个采样计算峰值和均方根，只写数值和滤波参数。通路名称要求动态编号和名称哈希一致。离线汇总要求唯一资源、未暂停、100 毫秒内连续两次同一直接通路且无竞争路由。共享资源保留原始观测，不强行归类。

仅在支持的稳定分支用输入 RMS 乘最大声道增益估计直接发送电平。任一声道增益变化、替代滤波路径、环停滞或采样不完整时跳过估算。通路总表可能包含其他音源。1e-5 是特定混音分支的系数判断，不能用作字幕可听阈值。尚未验证遮挡效果、下游混音、实际可听范围或运行开销。没有自动提交字幕。

在项目根目录运行，离线原生测试需要本机游戏文件和 Unicorn，模拟测试需要先编译 test_voice 和 test_mix。

    python test_native.py
    cl.exe /std:c++20 /utf-8 /O2 /MT /EHsc /Fobuild\test_mix.obj /Fe:build\test_mix.exe test_mix.cpp
    ./build/test_mix.exe
    cl.exe /std:c++20 /utf-8 /O2 /MT /EHsc /Fobuild\test_voice.obj /Fe:build\test_voice.exe test_voice.cpp
    python test_voice.py
    python mix_report.py E:\Game\vodka-win64-070-1816\app\leonida-voices.log --timeline

level 行依次为会话、毫秒、播放实例、通路、输入编号、输入 RMS、最大增益、估计线性 RMS、滤波状态。末尾的 dBFS 为观测到的最高估计值。
