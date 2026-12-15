# Leonida Cue Native 0.7.2 高频音频诊断

仅适配本机离线 1.0.2.1。ASI 同时检查 VISE 的版本、映像大小 184995840 和时间戳 0x6AF783D4。插件默认休眠。启动器仍用 0.7.5 + LARP 1816，保持原配置和缓存。正式字幕、音频识别和录音均关闭。只在本机保存数值观测，文件包含角色位置、节目、字幕摘要等游玩信息。

## 采集一次

1. 进游戏能控制人物后按 F11，确认英文面板显示 capturing，秒数和 MiB 增长。刚开始可能短暂显示 starting。
2. 先上车听歌一分钟，车载音量低中高各停约十秒。换几个台，尽量听到广告或说话，再开关电台、离车。方便时在游戏设置调整音乐音量并恢复，车载档位和设置分开分析。
3. 接近、远离路人，试一次隔墙或隔车。之后触发通缉，听警频、近处喊话和多路重叠。暂停再恢复。约十至十五分钟即可，不强求全部场景。
4. 再按 F11，等 saving 转为 saved 再退游戏。若出现 error，请保留会话目录。按住键只触发一次。游戏停止给 VISE 回调时无法响应按键，请恢复游戏后操作。

小键盘标记均可选。1 电台，2 警频，3 现场喊话，4 路人，5 调音量，6 几乎无声，7 遮挡，8 重叠，9 其他。使用 Num Lock 数字模式。可在 app/leonida-diagnostics.ini 添加以下配置，下一次开始时读取。各键取 Windows 虚拟键码十进制，0 禁用对应键，enabled=0 关闭所有手动标记。安装不写这个文件。

~~~ini
[markers]
enabled=1
1=97
2=98
3=99
4=100
5=101
6=102
7=103
8=104
9=105
~~~

自动标记 10～23 依次是玩家车辆、电台、曲目、车载音量、设置字段、通缉、字幕句柄、游戏计时器回退、语音上下文、加载画面、游戏时钟暂停、电台开关、回调间隔超 250 ms、节点池重置。时钟暂停和回调中断各自保留，不能独立证明暂停菜单。通缉读数与玩家是否被通缉的查询矛盾时显示 -1。读数异常不作为警频筛选条件。

## 离线操作

在项目根目录用 Windows Python 3.11 或更高版本。原始会话不会被分析命令修改。分析目录默认是会话下的 analysis，重复分析时用 --out 区分版本。旧的 0.7.1 日志仍用 read_survey.py。

~~~powershell
$base = 'E:\Game\vodka-win64-070-1816\app\leonida-diagnostics'
$s = (Get-ChildItem -LiteralPath $base -Directory | Sort-Object Name -Descending | Select-Object -First 1).FullName
python capture.py inspect $s
python capture.py verify $s
python capture.py replay $s --kind game --start 10000 --end 14000
python capture.py replay $s --at 30500 --bus 12
python capture.py replay $s --resource 0x008ad557
python capture.py analyze $s
python capture.py export $s --kind marker --out "$s\mark-export"
~~~

replay 默认输出变更事件，每行依次是毫秒、类型、对象、子编号、字段。删除行的字段为空。--at 输出指定毫秒前最后已知状态及其观测时间。--instance 是独立音源的节点槽或分层父对象编号，结合类型和 gen 才能标识一次实例。--person、--bus、--category 按编号筛选，--resource 按流号筛选。全量关联请用不带筛选的 analyze。--no-library 跳过本机字幕资源。Windows Cabinet 用于解压。inspect 和 verify 顺序读至最后完整块，后者还检查丢失、引用和字节账目，有异常时返回非零。CRC 损坏会明确报错，禁止跨坏块推断。异常结束可从完整前缀回放，目录中必须保留 session.json。

export 生成 events.sqlite、CSV、report.json 和 report.md。完整 SQLite 可能远大于采集文件，优先用 analyze 生成汇总。sources.csv 按独立音源及代次合并通路，dual_input.csv 仅保留同一采样时刻同混音轮次两路均有正输入的候选。mix.dot 与 reachability.csv 是会话内曾出现连接的并集，实际同时连通性要用 --at 复核。categories.dot 展示观测到的父索引。station_links.csv 是同时间段控制编号一致的候选，tracks.csv 单独核对原生曲目及毫秒时长。layers.csv 记录分层音源和流号候选。people.csv 使用摄像机坐标计算距离范围，variation_candidates.csv 只列同时满足上下文与流号的候选。native.csv 仅比对字幕摘要，不能由摘要推断音源。报告中的 changes 是变化条数，不能当作唯一对象数。

## 数据与证据边界

| 对象 | 已实现观察 | 限制 |
|---|---|---|
| 节点池 | 活动位图、容量、步长、所有活动类型和虚表 RVA | 仅对已核对的类型 0 和 1 深入解析。其余类型保留编号 |
| 独立音源 | 资源槽、序号、格式、声道、长度、样本计数、控制编号和暂停 | 格式不符保留原值，禁止用裸流号推定身份 |
| 分层音源 | 组、父代次、初始化、片段、当前及其他槽、局部换算、环读写头与可用量 | 初始化前保留父状态。初始化后枚举至多三个结构内槽位。槽位轮换不单独改变父代次。两次回调间完全复用同一组地址仍可能不可见 |
| 资源 | ADAT 头、流表分页、绑定序号、目录首尾及描述字。已定位布局 02、21、25、61 按十六进制记 | 特殊目录父子关系及全部分块属性尚未验证。未知布局只保留头和可核对引用 |
| 输入与总线 | 输入状态、局部峰值和 RMS、发送两组系数、滤波、总线编号、名称哈希、贡献者、连接和简单矩阵 | -1 电平表示没有可靠计量。复杂矩阵保留索引和标志。未判定所有总线表字段的峰值或 RMS 含义 |
| 分类 | 表索引、哈希、父索引、基础及动态字段、计算表数值 | 仍需音量对照验证单位和与单音源的关系 |
| 人物及车辆 | 玩家、附近列表、刚离开的车、车辆电台、坐标、角色模型、语音对象令牌、上下文 | 列表由游戏提供，不保证包含远处发声者。尚未取得每辆车发声对象到声音控制编号的直接指针关系 |
| 原生字幕 | 等待及显示句柄、代次、时间标签、去 CR 后 UTF-8 FNV-1a 64 位摘要 | 未证明逐句原生键与语音角色直接绑定，摘要相同仍需核对时间及语境 |

格式 11 使用第一类解码器的 +0x100 环，格式 5 和 0～3 使用另外两类的 +0x10 环。槽 +0x26 仅为局部原始值。0.7.1 会话 174294703 的 259 个窗口中，158635 次合格观测均在旧虚表条件失败。891 对相邻样本的读头与采样增量一致。详细证据见 [0.7.1 调查](INVESTIGATION-071.md)。新会话独立统计。资源加载、解码、读头推进、输入电平、可用输出及玩家实际听见的声音需要分别判断。距离衰减、遮挡、虚拟化、动态压低和最终输出增益尚未完成闭环验证，最终可听性保留 unknown。

## 文件格式与负载

- 每次开始新建日期时间目录。session.json 记录版本、结束状态、积压及丢失。capture.index 是 CSV 块索引。markers.jsonl 保存时间、标记号和三个参数。performance.csv 记录采集线程耗时、写入线程 CPU、回调间隔、队列与整个游戏进程内存。
- capture.lcad 使用小端序。块头 Python struct 格式 <4sIIIQIIII，依次为 LCAD、版本 1、序号、标志、时间毫秒、原长、存储长度、载荷 CRC32、头部前 36 字节 CRC32。标志位 0 表示检查点，位 1 表示 XPRESS_HUFF 压缩。首块自包含，之后约每两秒保存增量应用前的完整活跃状态。回放逐次比较重建与检查点。
- 行头 <QQQI 是键、观测毫秒、变更位图、模块编号左移 8 位加字段数。键由类型 8 位、对象 32 位、子编号 24 位组成。每个置位字段随后按索引升序写一个 uint32，浮点保留原始位。零字段表示移除，零位图且字段数非零表示仍观测到相同值。离线 Capture.events() 和 NAMES 提供可复用读取器与字段表。会话内部引用使用令牌，硬件音频和音频包均不落盘。
- 32 页队列约 127.35 MiB。每页 16300 行，轮转续扫。每轮软预算 8 ms，16 ms 为协作式截止，单次原生调用无法中途打断。目标间隔 16～500 ms，积压时优先延后目录、附近列表、分类扩展字段、次要扫描和活动源。回调慢、暂停和采集超预算会造成缺口。coverage、gap、fault 和 clock 分开记录进度、中断、失败原因、整帧损失。局部读取失败可能表现为对象消失，必须核对同轮 fault。
- 单文件 2 GiB、时长 30 分钟、剩余空间保护 5 GiB。状态错误码 1 写入或文件系统异常，2 空间不足，3 会话目录冲突，4 文件上限，5 游戏版本不符，6 采集回调异常。读错误码见 survey072.hpp 和 bridge.cpp。读错误计数与队列丢帧分别显示。

## 依赖、测试及参考

运行依赖现有 VODKA、VISE 插件宿主与 Luau UI、Windows Cabinet，编译使用 x64 MSVC C++20 与 VISE SDK。离线资源关联依赖本机 leonida.sqlite、FishSub 的 GameSub 资源及原版资源路径，均不随代码分发。Unicorn 仅用于本机游戏代码回归测试。未加入 GPU 推理或语音模型。

参考项目均不作为运行依赖。[Kerosene](https://github.com/ACDevkit/Kerosene/blob/ba9169ab45012678344d6495597385c6962bf197/src/game.cpp) 提供受管的附近实体数组读法。[BBC Mods](https://github.com/fxceless/bbc-mods/blob/7bd9aadd38333dccaf5fc6fa9d39ff86602fc47a/mods/custom-radio/src/game_bridge.rs)、[Spotify Radio](https://github.com/c4k3ss/GTA-VI-Spotify-Radio/blob/17096259ac697cc7c70a593338808de05835f330/asi/src/game.rs) 和 [Own Radio](https://github.com/Cosatal/Own-Radio/tree/9c85581cd4df63e6d3734b4fb4342b800669c4d1) 用于核对电台、分类与音量线索。[VISE 语音研究](https://github.com/letilav0/VISE/blob/e3be05ee3bf494edc08623b4a35f9392225013b2/docs/re-deep/ambient-speech-1.0.2.1.md) 用于区分语音对象、上下文与变体。未引入上述项目的游戏写入功能。

~~~powershell
cl.exe /std:c++20 /utf-8 /O2 /MT /EHsc /I "$env:VISE_DIR" /Fobuild\test_capture.obj /Fe:build\test_capture.exe test_capture.cpp
python test_capture.py
~~~

合成测试涵盖已知解码器、双声道、槽位轮换、父代次、300 节点、800 项中断续扫、混音环路、两次独立会话、错误版本、写入失败、容量与队列、断尾及校验损坏。旧版声音、原生优先级及混音回归单独运行。0.7.3 用真实数据分析证据，0.7.4 再决定保留的统一播放接口字段，0.8 才恢复字幕开发。

## 非正常结束和联合复核

若忘记停止直接退出，保留初始 session.json。以下两个命令不会改写原始会话。checkpoints.py 逐块核对 CRC 和索引并保存 recovery.json 与检查点连接表，不替代增量重建。capture.py analyze 执行完整重建，即使异常关闭仍保留可验证的成果。见到 no clean shutdown 时返回非零，先核对块数、尾部、引用及缺口再使用。crosscheck.py 针对默认 analysis 目录，将精确目录匹配、代次、正输入、原生句柄出现时间与本机字幕库关联。句柄复用或多候选不会授权直接去重。

~~~powershell
python checkpoints.py $s
python capture.py analyze $s
python crosscheck.py $s
~~~

本次结果见 [0.7.2 实机采集与恢复报告](SESSION-072.md)。
