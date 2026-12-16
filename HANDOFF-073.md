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

### 最新范围修订（优先于原计划中的设备分类）

用户明确电台字幕只需电台身份、实际片段、播放位置及有证据的说话人。不要求辨认街边收音机、商店或车辆型号。设备仅用于排除后台、重叠去重或有效输出证明。不得把“玩家在车内”或能否命名设备作为正式门槛。跟踪重点为台对象 +8 的控制槽、+14/+18 节目表、+354/+358 接收对象表，内容与输出证据分别确认。
- 05a016b 已提交首阶段。新增 test_station_native.py，分支测试 4 组通过。245c0a0 → 4da31b0 是关键候选公共音频句柄解析，指向全局 ab73aa0，步长来自 ab73a88。先确认上层对象与实际资源、节点、时钟、混音的关系。

### 第二阶段检查点

- 已写入 NATIVE-073.md 电台及公共句柄章节。程序内 245d970 在条件满足时迭代全台，5103080 倒序按类别及状态挑选曲目，+358 列表可反查接收关系。test_station_native.py 5 组通过。关键公共对象 4da31b0 校验两张表，+7e/+d4 → 参数块 +630 → 资源包已用合成对象验证。控制池与声音池独立。
- 下一步按原生链路优先查声音子类 +7c 包、流编号与节点创建，电台条目 +50 调度对象与 +1f0 句柄。人物请求入口已从原生哈希定位，当前上下文 4bf4970→4c07e40→5009180→51dc3c0→+1c8→+a3c，上一条 4bf44a0→5e8ff40→+94。两者返回前都做了相同整数变换。检查 +a3c 写入和实际音频变体，不能把上下文当台词。仍未回放 Mod。

### 第三阶段检查点

- f16716d 后新增 test_speech_native.py、test_subtitles_native.py。运行 python -m unittest test_control_logic test_station_native test_speech_native test_subtitles_native test_radio_logic，19 项通过。原程序索引 4390 条直接边和 2517 个全局访问点。
- 语音请求 +a38 读回最终改写后的键，伴随键由 43d2d60 取，25acfa0 → 2eabb0。原生字幕 1419460 发号与 14194c0 排队、35f310 取消、后续显示分离。详见 NATIVE-073.md。上下文与句柄均不可直接决定字幕身份。
- 下一检查点沿台条目 +50/+1f0 追踪实际片段，优先节目而非设备。然后继续人物资源 43d24f0 等、混音 5cb2d86 周围及字幕 360250 等。未对照 Mod 采集。

### 第四阶段检查点 · 优先读这里

- 49ef92e 后已验证节目表 245e150 → 11741b0 → 11b0a90 → 条目 +78 → 台 +360 → 描述 +8。**设备身份不再是前置条件**。台 +14/+18 反查条目。条目 +90 四条分派与 +50 调度、时钟回退见 NATIVE-073.md 最后章节。+1f0 只适用第 4 类。1 类 +340/+348。2 类 +a8 是外层语音，可接请求 +a38。3 类 +c0。仍需核实实际消费和字幕资源。未以 Mod 数据替代程序证据。
- python -m unittest test_control_logic test_station_native test_program_native test_speech_native test_subtitles_native 通过 25 项。另运行 python test_radio_logic.py 通过。python audio_index.py build/control073 得到 6554 条直接边及 2517 处全局访问。模拟器三操作数 AVX 回归及测试限制见 NATIVE-073.md。后续凡三操作数指令都应独立交叉核对。
- 下步从 8404b0 → 4de14c0 → 虚表 +80 查声音资源与节点关联。优先追内层语音请求 +1c8 → 5216f80 → 43d2dc0/43d2d60 → 25acfa0，及 Scanner/Speech 混音（5cb2d86 附近引用为线索）。后续原生目录、混音空间处理、实际显示、环境边界、全部历史回放和必要的集中验证仍按目标附件推进。当前无需启动游戏。

### 第五阶段检查点 · 当前恢复点

- 在 009d536 基础上增加音频虚表 65f93a0 +80 → 43d2860，51ab740 → 2eabb0 两个完整键，43d29d0 → 7c640 → 4fffa90 → 4fffb00 低 29 位二分查找，声音对象 +108/+10a 取包槽和目录行。部分包只检查伴随键。4f13090 分支、1107c0 目录布局与实测表见 NATIVE-073.md。尚需从 +126、b14f6259 追到公共节点与输出。
- 新增 test_stream_native.py。运行 python -m unittest test_control_logic test_station_native test_program_native test_speech_native test_subtitles_native test_stream_native，30 项通过。python test_radio_logic.py 单独通过。python audio_index.py build/control073 输出 6681 条直接边和 2519 处全局访问。
- python audit_native_catalog.py 只读原始 audio.rpf、movies.rpf 及 FishSub 上游静态目录和字幕。结果 build/control073/catalog.json，可重新生成，未使用 Mod 采集。3,417 条短语音全有单一台名。分轨节目 208 个多来源、130 个无台名。517 跨库共用，中文序列逐字相等仅 24。主资源静态匹配和实际播放保持分离。
- 继续原程序调度与输出、警频通路、空间处理、字幕实际显示和环境边界。之后才回放历史，集中处理 47/10/538/6292 等待查运行时项。没有打开游戏或改安装。

### 电台称呼索引

- 9c5f5b2 后新增 station_catalog.py 与 test_station_catalog.py。命令 python station_catalog.py build/control073/stations.csv。5,109 项对应 33,728 行，逐句 speaker 非空数为 0。4,718 项静态单一台名或节目来源，338 项多台或未知，53 项视频。可据来源称呼，不猜主持人。该表没有游戏实时状态。
- 在第五阶段命令末尾加 test_station_catalog 后共 33 项通过。原生主线仍按第五阶段续查。

### 第六阶段 · 独立节点

- 用户以电台、片段、说话人为目标，无需命名物理设备。优先原程序，勿提前用 Mod 采集倒推字段。
- 43d29d0 的声音 +126 已接到节点池，+108/+10a 经 b14f6259 进入节点 +68。读头提交与复制量不同，详见 NATIVE-073.md。测试命令在前一阶段基础上加 test_node_native，共 39 项通过，独立电台测试通过。索引 6922 直接边、2519 全局访问。
- 续查 4e37e50 → 池结果 +c 位 20 → 4dcc370 输入门控，7aa00 声道绑定及节点回收，再追踪 4dcc8f0 发送。历史回放仍未开始。

### 第七阶段 · 混音门控

- 已验证节点回收、声道选择、结果 +c 位 20、连接编码、发送计数反例、总线分级与休眠。详见 NATIVE-073.md。跟踪应先绑定同一轮节点和输入，+7dc 不能单独证明写入。程序地址为原程序 RVA。未更改 Mod 和安装。
- python -m unittest test_control_logic test_station_native test_program_native test_speech_native test_subtitles_native test_stream_native test_station_catalog test_node_native test_mix_native 共 49 项通过，python test_radio_logic.py 通过，python audio_index.py build/control073 为 7071 直接边和 2523 全局访问。
- 续查节目条目到下层资源及分层节点、Scanner 与直接语音路径、空间分类和原生字幕显示。设备类型不再列为阻塞条件。保持原程序优先。

### 第八阶段 · 台号和分组

- 12df1a0 原程序确认台 +360 描述 +3c/+40、分组直接与间接列表。native_station_graph.py 用旧映射中的单一来源为台名依据，20 台有多条支持。全部 208 条共用广告静态候选集合吻合，无需设备名称。测试命令再加 test_native_station_graph 后 53 项通过。索引 7186 直接边、2523 全局访问。
- 重要新线索。旧 radio_map.records 按固定 +27 和 +31 读后续字段，实际应从类型 08 声音相对十进制 21 读引用，经 w 表 bf49cb 查类型 0c。0c11 布局需按 +5/+9 读，0c00 按 +2/+6。待保存独立解析和回归，沿 402 串场、6 台呼、130 新闻核对。暂不改旧安装。

### 第九阶段 · 附加节目

- 运行 python native_program_map.py build/control073。538 个单一静态候选，含 402 串场、6 台呼、130 新闻。50 个还有上游完整包对集合核验，488 个缺少这项核验。旧 1899 个映射保持原样。七个同流号例子见 NATIVE-073.md。程序只读，不使用采集文件。新闻组 5e40d848，7 条多余未强配。
- python -m unittest test_control_logic test_station_native test_program_native test_speech_native test_subtitles_native test_stream_native test_station_catalog test_node_native test_mix_native test_native_station_graph test_native_program_map 通过 57 项，python test_radio_logic.py 另通过。上一阶段索引规模未变。
- 仍按原程序优先，未进入 Mod 交叉验证。下阶段可从 4f2a520、4ee8a10 看分层轮换、实际消费和结果位，以及 5cb2d86 附近的通路，再补空间、原生字幕与普通音效边界。若后续回放，保留 538 项候选等级，不要覆盖旧表。无需用户进游戏。

### 第十阶段 · 分层消费

- 新增 test_layer_native.py，完整测试在第九阶段命令末尾加 test_layer_native，共 65 项通过，独立电台测试通过。索引 7226 直接边、2523 全局访问。4f2a520 → 96370 → 4f4f9c0 → 524a00。+c3 当前、+c4 前槽。524f11、525265 的 +1c 在供应不足时可大于实际提交，4e626e0 分支仍可在局部比较量为零时消费。三段 SIMD 标量运算复算范围见 NATIVE-073.md。
- 下一步继续原程序警频、现场语音和总线路由，空间分类、字幕显示、环境音边界。暂不实机。正式显示前要求同代同轮数据。电台用节目归属，无需区分设备。

### 第十一阶段 · 警频初始化和请求门控

- test_scanner_native.py 新增 5 项，完整 70 项和 test_radio_logic.py 通过。audio_index.py 已排除全游戏通用坐标解包的 12632 条直接引用，剩 9503 直接边、2593 全局引用。混音器的静态初始化方向为 SpchDsp_0..7 → ScannerFE → ScannerPos → SFX Mix 等，存在其他并行出口。b99f80 的 +10/+18 两句柄请求分支按选择标志及最近点的平方距离判断。只证明局部请求，不能假定持有目标台词。
- 接续重点。先看 b99f80 的两个调用者与声音 4a75b0 类型，确认是否有实际台词关联，另外追 2a9c2e0 → 840aa0 的 6b..72 关联。查输入增益、动态分类、遮挡、原生字幕显示及环境音边界。暂不实机回放，待原程序逻辑优先查清后才用已有采集对照。

### 第十二阶段 · 处理槽复用

- 已确认 5cb2e8a、180e440 注册 aa368e8 池，2a9c100、2a9c2e0、840aa0 以请求 +a30 和描述解引用结果复用处理槽。槽不是台词身份。test_scanner_native 增至 6 项。完整回归共 71 项，独立电台通过，索引 9532 直接边、2599 全局访问。
- 接续顺序保持。原程序中 b99f40 与 c034e0 通过函数表 65aa3e0、662dc80 关联，4a75b0 是候选创建入口。接着查直接发送的矩阵/动态分类、空间和遮挡、字幕实际显示和环境边界。后续才拿已有采集核对。不要把上游称呼或槽复用当作运行时播放确认。

### 第十三阶段 · 电台短语音

- 用户只需识别哪个台、哪段内容及可靠的说话人称呼。无需识别发声设备种类。native_radio_voice.py 生成 build/control073/radio_voices.csv，18 台 20 voice，3343/3417 带语音引用，台与流仍有 51 组冲突。六项测试加入，77 项通过，独立电台通过。索引 10874 直接边、2599 全局访问。原有 SQLite 及 audio.rpf 退出时有未关闭文件警告。
- 新断点。2459cc0 在条目 +78 后还解引用首指针才读取 +360。显式请求 +128 非零绕过台默认声音。检查首指针初始化及真实 voice 的 finish 前后关系。再按第十二阶段处理空间增益、原生字幕显示和环境边界，原程序调查后再处理已有采集。保持目标活动。

### 第十四阶段 · 电台初始化

- 用户明确电台名足够，无需查具体主持人或设备。已解决 +78 首指针，242ed0c 自指写回。143 个描述，141 个初始列表引用，全部 18 个语音所属台均在内。78 项测试及独立电台测试通过，索引 10879/2599。退出资源警告仍在。下一步转原生混音分类与增益、空间和遮挡、字幕显示及环境边界，之后回放历史数据。未改游戏。

### 当前执行边界，优先于此前调查顺序

用户明确停止无限细分。只处理有语言内容且游戏原生未提供相同字幕的音频。目标为确认播放和进度、使用可靠的来源称呼、能按时间轴显示对应字幕。暂缓可听性研究。电台用台名，警频和现场语音按既有证据，缺少细节用通称。只追影响选句与去重的字段。无需主持人、设备或更细身份。优先把现有播放证据接到字幕查询并离线验证，正式游戏内启用沿用原先分阶段约定。
已保存 test_category_native.py 的五项原程序测试。43c040 递归按 +108 父、+10a 本项、+10c 子槽合并参数，+13c 位 0x10 可独立跳过父级 +4 倍率。此信息不作当前显示门槛。

### 原生字幕绑定已定位

见 NATIVE-073.md 末节。142dcf0 将同一份参数送入语音请求与字幕控制器。优先按外层实例关联 +1c8 请求、+b0 控制器、+d8/+dc 文本查询对、行 +10 显示句柄及播放位置。2a9d2e0 可自动生成文本键或沿用指定键。生成键不代表有文本或已显示。普通对白样例已核对原音频目录，未核对实机显示。用户要求先参考原生绑定，本轮只增加离线验证和文档，未改安装版。

已完成普通对白键对照，详见 NATIVE-073.md 末节与 audit_speech_bindings.py。默认键必须带 voice。已验证无字幕也可初始化语音，现有采集无法证明逐次运行时覆盖。没有修改安装版。

### 0.8.0 显示接入

见 RELEASE-080.md。正式 ASI 已接入安装目录，旧的 F11 采集保留。默认日志在 app/leonida-diagnostics/LC080-*.tsv，使用 python report080.py 核验，优先区分候选、提交、原生显示列表和文本读回。历史重放验证 138 个不同候选，实机需单独验收。不要用历史候选计数推断全游戏覆盖率。后续跟进真实显示问题，暂缓音量和设备细分。

### 0.8.1 多行与稳定显示

见 SESSION-081.md。0.8.0 已实机验证，轻量日志确认 91 次上屏，部分重复。0.8.1 使用组合分行与短读取缺口保护，测试后使用 python report080.py 分析 LC081-*.tsv。用户明确禁止按通缉等级拦截警务字幕。依据实际资源播放与通路继续判断。游客和本地人只有语言表与人物上下文候选，仍不能安全分配具体身份。

### 0.8.2 节目进度与原生共存

见 SESSION-082.md。已接入新的选句与显示规则，轻量日志 LC082。不要把调度语音的 SpchDsp 发送等价为最终输出，通缉状态不参与过滤。
