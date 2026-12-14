# Leonida Cue Native

面向 GTA VI 1.0.2.1、VISE 和 VODKA 0.7.0 1816 的独立诊断插件。当前版本 0.4 只观察，不发送字幕。F11 切换状态窗口。进入可操作场景按 F11 后采集，不录制声音。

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
python analyze.py E:\Game\vodka-win64-070-1816\app\leonida.log
```

转换脚本要求离线单实例，Python 3.11 或更新。输出 leonida.sqlite。分析器按当前资源版本核对固定数量。运行游戏无需 Python。使用原有启动修复版.cmd。回退时先退出游戏，禁用新 ASI 和 diagnostic.luau，再恢复旧 ASI 和脚本的 .disabled 后缀前文件名。

## 诊断事件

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
