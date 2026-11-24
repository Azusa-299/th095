---
name: add-level-replay-alignment
description: Add a TH095 level or scene and verify that the reimplementation follows the original replay without deterministic state divergence.
metadata:
  short-description: Add levels and validate replay alignment
---

# TH095 关卡添加与录像对齐

在本项目中新增 LV2 及后续关卡时，目标是行为复刻一致。不要复制一份
`LevelScene`，也不要用“能通关”或“最终分数相同”证明录像一致。录像只保存输入和
初始 seed；一旦某个 tick 的状态或 RNG 顺序不同，后续输入会在错误状态上继续执行，
最终必然可能分叉。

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
- `sceneCount` 和 `sceneOffsets` 覆盖新场景；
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

## 录像不分叉验收

### 比较顺序

对原版基线和复刻版 trace 从 tick 0 开始逐行比较，第一处分歧比最后的分数更重要。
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

- 原版和复刻版使用相同 replay header、seed 和输入流；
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
