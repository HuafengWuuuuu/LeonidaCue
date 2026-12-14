# Leonida Cue Native

面向 GTA VI 1.0.2.1、VISE 和 VODKA 0.7.0 1816 的独立诊断插件。当前版本 0.2 只观察，不发送字幕。F11 切换状态窗口。进入可操作场景按 F11 后采集，不录制声音。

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

police_map.py 从 ADAT 目录导出实际绝对位置区间。at_position 仅接受已知属于 audio.rpf 的位置。lookup 对单一解码流从头连续最多 16 包、首个 2048 字节块内完整包进行长度还原和字节复核，不能混合播放实例。两者只确认资源身份。播放时仍须另取输出侧消费事件、时间与停止状态，不能由文件读取、解码、通缉或队列触发字幕。当前 ASI 不采集这些数据。

## 语音资源验证

在 police_map.py 之后运行 python speech_map.py 并传入 GameSub 目录，再执行 python test_speech.py 和 python playback_gate.py。后者是离线合成契约测试，尚未接入游戏。context 采用游戏返回的最终哈希，不能将其等同于音频资产。

本机游戏 1.0.2.1 静态核对结果。当前语音上下文来自活动语音对象，最近一次语音来自历史字段。两者均对内部上下文编号做最终混合。通用语音状态位和上下文不能给出 take 或采样位置。警频取消接口遍历报告队列，队列没有证明实际播放。

游戏音频提交函数在传给 XApuEnqueueCommand 前跳过长度字段两字节，提交最多 960 帧，结果从 XApuDequeueResult 取回。这只能定位解码器侧。禁止将该计数当作实际播放进度。需要独立的、与同一语音实例关联的源采样消费位置，静音、暂停、停止及实例代次必须可区分。当前没有接通该数据源。
