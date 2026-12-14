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


