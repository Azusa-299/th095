---
name: add-level-replay-alignment
description: Add a TH095 level or scene and verify that the reimplementation follows the original replay without deterministic state divergence.
metadata:
  short-description: Add levels and validate replay alignment
---

# TH095 关卡添加与录像对齐

在本项目中新增 LV2 及后续关卡时，目标是行为复刻一致。不要复制一份
`LevelScene`，也不要用“能通关”或“最终分数相同”证明录像一致。录像文件包含场景信息、
配置快照、初始 seed、输入流、每 30 tick 记录的 FPS trailer，以及保存结果的时间戳、
分数、慢速率和 USER 元数据；其中真正驱动逻辑的是场景/配置、seed 和输入流，FPS
trailer 还应保持格式和运行时记录语义一致。只要某个 tick 的状态或 RNG 顺序不同，
后续输入就会在错误状态上继续执行，最终可能分叉。

## 必须先读的文件

- `docs/level-module-architecture.md`
- `src/scenes/scene_table.cpp/.hpp`
- `src/scenes/mission_data.hpp`
- `src/scenes/level_profile.hpp/.cpp`
- `src/scenes/level_load.cpp`
- `src/scenes/level_sim_vm.cpp`
- `src/scenes/level_sim_tick.cpp`
- `src/scenes/level_sim_photo.cpp`
- `src/scenes/level_replay.cpp`
- `src/sim/replay_trace.cpp`

`th095-main` 只能用于提出假设和查找命名线索。原版 `th095.exe`、原版录像、DAT
资源和 IDA MCP 的反汇编结果才是行为依据。

## 不可破坏的运行时边界

关卡差异应优先落在资源和配置层：

- `scene_table.cpp`：LV、场景、STD、敌机 ANM、ECL、BGM 的映射。
- `mission_data.hpp`/`LevelProfile`：照片要求和任务数据。
- DAT 中的 `world*.std`、`enm*.anm`、`ecl*.ecl`：关卡脚本和资源。

公共流程继续由以下模块提供：

- `level_sim_*.cpp`：玩家、相机、ECL VM、敌机、子弹、照片判定和结算时序。
- `level_world.cpp`：STD 摄像机脚本和世界渲染。
- `level_render.cpp`：公共绘制顺序、遮罩、HUD 和特效。
- `level_photo.cpp`：照片捕获、消弹、分数和 best shot。
- `level_replay.cpp`：录像读写、回放和保存界面。
- `level_update.cpp`：暂停、失败、成功和菜单状态机。

不要在公共模块中散布 `mission == 10`、`level == 1` 之类的分支。只有当 trace
证明某个关卡需要新的 VM 服务、STD 操作或照片规则时，才添加独立的能力模块，并
通过 profile 能力或明确的接口接入。

## 新增关卡流程

### 1. 盘点原版资源

先确认目标 DAT 的资源存在且长度可解码：

```powershell
python tools\archive_manifest.py build\th095.dat
.\build\th95.exe --extract build\audit-lv2 build\th095.dat
python tools\ecl_inspect.py build\audit-lv2\ecl3_a.ecl
python tools\anm_inspect.py build\audit-lv2\enm3.anm --ids-only
```

记录每个场景的 ECL 文件、敌机 ANM、STD、BGM、脚本数量和关键脚本 ID。不要先
改 C++ 来掩盖资源名或资源表错误。

### 2. 添加场景配置

在 `scene_table.cpp` 登记每个场景，并确认：

- global id、level、scene 三者一致；
- `sceneCount`、内部场景偏移表和场景条目数组覆盖新场景；
- `mission_data.hpp` 的照片数、caption 和背景索引正确；
- `LevelProfile` 能从该 id 解析出完整资源。

编译后先验证错误 id 会失败、有效 id 能加载。照片要求在 `LevelScene::reset` 中会
先从 profile 初始化，ECL opcode 141 仍应在首个 VM tick 中确认或覆盖它。

### 3. 先运行原版基准

为每个场景准备至少一份原版录像，保存原始文件，不修改输入和 header。记录：

- header 中的 level、scene、seed 和输入 tick 数；
- 每次快门的 tick、成功/失败、目标数、子弹数、照片分数；
- 首次生成 boss、符卡宣言、弹幕 volley、碰撞和退场的 tick；
- 最终分数、照片数、结果状态和录像停止 tick。

如果原版没有直接导出 JSONL，使用受控运行、IDA MCP 观测点或已有录像采样工具建立
同等事件表。不要凭肉眼截图推断 RNG 或执行顺序。

### 4. 先让复刻版无诊断运行

每次修改后重新构建并检查：

```powershell
cmake --build build --config Release -j 4
.\build\th95.exe --verify build\th095.dat
.\build\th95.exe --replay-trace build\replay\lv2-1.rpy build\lv2-1.trace.jsonl build\th095.dat
```

trace 的 `summary` 必须满足：

- `stop` 与原版相同，通常为 `input_exhausted` 或明确的结果退出；
- `consumedTicks` 等于录像输入 tick 数；
- `fault=false`；
- `unsupported=0`；
- `score`、`photos`、`requiredPhotos`、`cleared`、`dead` 与原版一致。

任何 unsupported opcode、variable、missing service、unresolved jump 或
budget exhaustion 都是未完成状态，不能进入“视觉对齐”阶段。

### 5. 验证录像保存流程

新增关卡不能只验证“读取已有录像”。还必须验证现场游玩结束后保存录像的行为，
因为保存时机、header 字段和压缩容器错误会导致录像列表能显示但无法可靠回放。

至少检查以下项目：

- 结果页打开时才写入 timestamp 和 score；回放模式不修改成绩存档或写入新录像；
- 录制过程中每个逻辑 tick 写入 held、pressed、released 三个 little-endian `u16`，
  并在第 0、30、60……个 tick 写入 FPS trailer；
- `inputLength`、`trailerLength`、decoded body size 和 compressed payload size
  与实际数据一致；
- 文件名、槽位覆盖、录像名的八字节空格填充、保存后重新扫描列表均与原版一致；
- body header 中的 scene、level、scene index、seed、config、timestamp、score、
  slow rate 和输入/ trailer 长度字段位置正确；
- LZSS 编码、两轮 XOR 加密、`t95r` 容器头以及两个 USER 块均可被原版和复刻版读取；
- 保存出的录像重新加载后，场景、seed、输入 tick 数、输入三元组和 trailer 完全一致，
  并重新通过完整 `--replay-trace` 回放。

行为对齐时应区分两类字段：scene、level、scene index、seed、config、输入流和
trailer 是回放驱动或格式完整性字段；timestamp、score、slow rate、录像名和 USER
块是保存结果字段。后者不要求每次运行字节相同，但必须符合原版的写入时机、布局和
解码结果。若录像 header 中携带了会影响逻辑的 config，回放加载流程必须将其应用到
运行时，而不能只读取 seed。

建议至少执行一次“录制—保存—重新扫描—重新加载—完整回放”的闭环测试，并保留：

- 原始录制输入和保存后的 `.rpy`；
- 保存前后的 header、input、trailer 和 USER 块解析结果；
- 重放 trace 及第一处分歧报告；
- 与原版保存文件的结构差异报告。

### 6. 创建 replay frames 进行视觉对照

逻辑 trace 通过后，再使用固定检查点生成复刻版截图。截图对照不能替代逐 tick
trace；它用于定位模拟状态已经一致但绘制顺序、ANM、遮罩、世界摄像机或结果页仍有
差异的情况。

复刻版使用无窗口 trace 和有窗口截图两条路径分别验证：

```powershell
cmake --build build/lv1-audit-ctest --config Release -j 6
$game = './build/lv1-audit-ctest/th95.exe'
$replay = 'build/replay/th95_01.rpy'
$archive = 'build/th095.dat'
& $game --replay-trace $replay build/lv1-audit-ctest/visual-check.jsonl $archive
& $game --replay-frames $replay build/lv1-replay-frames-local $archive
```

此例假设已配置独立的构建目录。从仓库根目录运行；其他构建目录应同步替换路径，
而不是混用旧 EXE。`--replay-frames` 需要可用的 Direct3D 设备。它按零基录像输入序号
输出 `<tick>.png`，并在结算显示第 60 帧输出 `result.png`。可用环境变量
`TH95_REPLAY_CHECKPOINTS=0,60,120,240,...` 指定该场景的零基 tick；未指定时保留
LV1-1 的默认数组。`tools/level_visual_audit.py` 可根据 trace 的首个、第二个和最后
一个快门事件生成检查点，再驱动原版与复刻版采样。失败或未结算的样本不要套用成功页取图条件。

原版 GUI 采样必须串行运行，避免多个实例互相退出。复测画面时，可在新的输出目录用
`--retail-captures <已有目录>` 复用原版 PNG；工具会检查录像、DAT 的 SHA-256 和检查点，
不匹配即失败。完整 trace 的最后一个输入没有后继 input callback，应在 `0x420981`
（帧绘制完成后）采集；priority-3 的 Replay draw 回调仍早于倒计时最终写回。

每个关卡至少固定以下类型的检查点，并在原版与复刻版使用相同 tick：

- 入场首帧、玩家进入可操作状态和首次攻击前；
- 瞄准中的稳定帧、快门释放帧、闪光首帧和闪光结束帧；
- 第二次及最后一次快门前后；
- 退场特效、结算页打开和结算页稳定帧；
- 失败、碰撞或录像输入耗尽等特殊路径（若该录像覆盖）。

在独立数据目录运行原版，从 Replay 浏览器加载同一份录像。记录两边的可执行文件版本、
录像和 DAT 的 SHA-256、相关配置、截图文件名和采样阶段。用调试器观察原版输入游标，
把截图对到该输入处理后的渲染帧，而不是按文件名或录像播放秒数猜测。结算稳定帧按结果
页打开后的显示帧数配对。保留原始截图，比较时统一使用不含窗口边框的 640×480 RGB
图像；尺寸不匹配时先重采，不用缩放掩盖差异。

建议为每个检查点生成三联图或四联图：原版、复刻版、绝对差分，以及放大后的差分。
至少报告以下区域的 RGB 平均绝对误差，并保留原始图片：

- 全屏；
- 可玩区域（通常为 `x=128..511`、`y=16..463`）；
- 照片内框；
- 结算背景和最佳照片缩略图区域；
- HUD、遮罩和闪光覆盖区域。

误差用未放大的差分计算，范围是 0–255。需要定位局部差异时，按相同方法切出照片、
缩略图或 HUD 并记录裁剪坐标。平均误差降低不代表画面完全相同。

差异分析顺序应为：先确认两版截图对应同一逻辑 tick，再确认模拟 trace 的状态一致，
最后按“世界/STD 摄像机 → ANM 脚本和 layer → 遮罩/滤镜 → HUD → 照片和结算页”的
顺序定位。若差异只出现在结果页缩略图、滤镜或入口动画，不应回写玩家、敌机或 RNG
模拟逻辑。

视觉对照目录至少应包含：

- 原版截图和复刻版截图；
- 检查点清单及对应 tick；
- 三联图/四联图；
- 每个区域的误差统计；
- 仍未解释的差异及下一步观测点。

## 录像不分叉验收

### 比较顺序

对原版基线和复刻版 trace 从 tick 0 开始逐行比较，第一处分歧比最后的分数更重要。
如果比较的是保存后的录像，先分别解析容器和 decoded body，再比较语义字段；不要把
timestamp、USER 块或压缩后的字节差异直接当作模拟分歧。
至少比较以下字段：

1. 输入：held、pressed、released。
2. 随机流：每 tick 的 seed；涉及 ANM 的事件还要比较 effect seed。
3. 离散状态：cameraState、enemyCount、bulletCount、photos、attempts、score、
   shutter/collision/结果事件。
4. 事件内容：boss 位置、快门 success、photo targets、photo bullets、照片尺寸、
   distance multiplier、消弹和退场特效。
5. 连续状态：player、camera、charge、remaining、timeScale。相同构建环境下应尽量
   完全相同；跨编译器比较时可使用明确的小容差，但不能放宽会改变分支的值。

### 第一处分歧排查

按以下顺序定位，不要直接修改最终分数：

1. seed 首先不同：检查 RNG 调用次数，尤其是子弹生成、ANM 初始化、照片消弹和
   退场特效。
2. seed 相同但敌机/子弹数量不同：检查 ECL opcode、脚本时间、wait、线程顺序和
   actor 删除时机。
3. 状态相同但照片结果不同：检查照片矩形、目标扫描顺序、冻结帧、消弹时序和
   score multiplier。
4. 模拟状态相同但画面不同：检查 ANM script、layer、遮罩、滤镜、入口动画和
   world STD 摄像机，不要回写模拟器逻辑。

修复后从第一处分歧前重新跑完整录像。只验证分歧后的局部截图是不够的。

## 每关验收门槛

关卡只有同时满足以下条件，才能标记为“录像对齐”：

- 原版和复刻版的场景、配置、seed、输入流和 trailer 语义一致；
- 保存结果的 timestamp、score、slow rate、录像名、USER 块和容器字段符合原版写入
  时机与布局；允许运行时间不同造成 timestamp 等元数据值不同；
- 全部输入 tick 被消费，没有提前结束或额外等待；
- 首次分歧不存在，或每个允许的浮点字段都在事先写明的容差内；
- 所有快门、照片结果、碰撞、符卡、boss 退场和结算 tick 一致；
- 最终 score、photos、cleared/dead 和停止原因一致；
- `fault=false` 且 `unsupported=0`；
- LV1 六关回归仍通过；
- trace、资源清单和差异报告保存到 `build/` 或测试基线目录。

如果只达到“能运行”或“最终分数一致”，状态必须写成“未对齐”，不能宣称同一录像
不会分叉。

## 推荐的推进顺序

先完成 LV2-1 和 LV2-2 的原版 trace 与复刻 trace，再批量处理 LV2 其余场景。每修复
一个通用 VM、RNG 或照片时序问题，都重新跑 LV1 回归。LV3 以后应复用已经验证的公共
模块，只新增资源配置和被 trace 证明必需的能力；不要为每个 LV 建立一套复制的场景
状态机。
