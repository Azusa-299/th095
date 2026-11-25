# LV3 录像逐帧对照（历史排查记录）

> 下文保留早期未对齐时的证据，不代表当前状态。2026-11-25 的完整回归已覆盖
> LV1—LV4 共 29 场；当前结果、容差、原版基线及视觉差异见
> [LV1—LV4 录像对齐报告](lv1-lv4-replay-alignment.md)。

LV3 八个场景使用 `th95样本/全通关REPLAY/th95_ud31.rpy` 至 `ud38.rpy`（原版日版 1.02a）。
对照方法、判定门槛与术语见
[关卡添加与录像对齐](skills/add-level-replay-alignment/SKILL.md)。

## 当时结论

**LV3 八个场景都还没有录像对齐。** 资源表、`LevelProfile`、ECL 加载和照片规则已可用，
`fault=false`；本轮补齐了 LV3 脚本真正用到的 VM 能力，修掉了快门帧缺失的 20 个取景火花，
未支持项从每关两万余次降到只剩激光类 opcode。但每个场景在同一份“全通关”录像里仍然
提前阵亡，因此不能宣称分数或通关。

| 场景 | 录像 | 输入 tick | 登记分数 | 复刻结果 | 首处分歧 |
| --- | --- | ---: | ---: | --- | --- |
| LV3-1 | `th95_ud31.rpy` | 3975 | 131810 | tick 1151 阵亡、2/5 张、36630 分 | tick 461（boss 定时位移相位） |
| LV3-2 | `th95_ud32.rpy` | 2456 | 51180 | 输入耗尽、3/5 张、0 分（未结算） | 未采样 |
| LV3-3 | `th95_ud33.rpy` | 2016 | 102150 | tick 456 阵亡、1/5 张、11770 分 | 未采样 |
| LV3-4 | `th95_ud34.rpy` | 3077 | 82190 | tick 1029 阵亡、2/6 张、26540 分 | 未采样 |
| LV3-5 | `th95_ud35.rpy` | 2394 | 56470 | tick 371 阵亡、1/5 张、4670 分 | 未采样 |
| LV3-6 | `th95_ud36.rpy` | 3094 | 79100 | 输入耗尽、7/7 张、16220 分 | 未采样 |
| LV3-7 | `th95_ud37.rpy` | 3764 | 81190 | tick 1609 阵亡、2/5 张、32040 分 | 未采样 |
| LV3-8 | `th95_ud38.rpy` | 2097 | 88410 | tick 728 阵亡、1/4 张、4500 分 | 未采样 |

LV3-2、LV3-4、LV3-6、LV3-8 的 `unsupported` 计数来自激光 opcode（145/146/147），
其余场景已为 0。LV3-6 虽然照片数达标，但这一份录像里复刻只跑了 16220 分，远低于登记
分数，仍按“未对齐”记。

## 本轮补齐的 VM 能力

全部按原版 `th095.exe` 反汇编（跳转表 `0x40F843`，索引 `opcode-1`）核对，不是照搬参考仓库。

### 1. 浮点与三角函数（`0x409625` / `0x409F7F` / `0x409F7F` 附近）

- `op 18`：浮点 `/=`，LV3 脚本用它把间隔除以 60（`ecl6_a` 脚本 7）。
- `op 37`：把操作数折进 `(-PI, PI]`。原版调用 `AddNormalizeAngle`（`0x41B500`），
  实现是**单精度**加减 `2π`，每侧最多 0x20 次；复刻原先直接 `f80` 归一化，边界值会差一位。
- `op 38`：原版先用 `AddNormalizeAngle` 归一化角度再取 `cos/sin`，复刻原先跳过了这一步。

### 2. 比较族 `40..51`（`0x4215F0`）

偶数 opcode 比较整数、奇数比较浮点，顺序为 `==`、`!=`、`<`、`<=`、`>`、`>=`；
命中时用裸操作数 2 作为新时间、裸操作数 3 作为有符号位移。原先只实现了 44/47/51，
LV3 用到 45/48/49/50。

### 3. ECL 插值器（`0x4117F0` 安装，`0x41E7F8` 帧尾推进）

- 每个 ECL 上下文有 8 个 0x30 字节的槽（`context+0xA4`）。`op 36` 安装：
  操作数 0 是**裸浮点变量号**（`10009.0f`），1 是持续 tick，2 是回调索引（0..6 线性、
  7 为 Hermite），3 是缓动模式 1..6，4..7 是参数。
- 帧尾对每个已安装槽：`timer++`、截断到 duration、`progress = timer/duration`、
  按缓动模式变形、回调写回目标变量，最后一个 tick 释放槽。
- `op 35` 是"用已知值插值"：`target = (a-b)*factor + b`。原版把操作数 2 解析两次
  （一次进差值、一次进加法项），所以操作数 2 是随机变量时会抽两次，复刻按同一顺序实现。
- 写入目标若是 `10042/10043/10044`（调用参数浮点），原版帧尾会把这次位移转成速度、
  还原位置，并重算移动角度。

### 4. 敌机 ANM 从单槽改为六槽（`op 54/55/56`，`0x40A39B`）

原版每架敌机带六个主 ANM 对象（`enemy+8`，脚本在 `enemy+0x2D4`），统一在敌机更新末尾
（`0x43A600`）依次推进，随机指令从全局 16 位种子取数；`op 55` 装 6 个连续脚本、
`op 56` 装 6 个显式脚本。LV3-1 的 `ecl6_a` 脚本 5 用 `op 55 17`（装 17..22），
`enm6.anm` 里这些脚本都存在，单槽推进会少算随机抽取，所以改成六个槽位并逐槽推进、逐槽绘制。

### 5. `photoTargets[8]` 与变量 10081/10082/10083

`op 109`（`0x40BCDF`）不只是在敌机上置 boss 标志：非负操作数会把敌机写进
`photoTargets[slot]`（`0x26AE00`）并记下槽位（`enemy+0x2BE5`），负操作数清空自己那一槽。
变量 10082/10083（`0x410C1B`/`0x410C2F`）读的正是 `photoTargets[0]->worldPosition`，
LV3-1 脚本 6 每 tick 用它做环伺中心。复刻原先没有这个槽位表，读取直接记成未支持变量。
`--replay-trace` 的 `boss` 字段也改成读 `photoTargets[0]`，与原版 GDB 采样口径一致。

### 6. 快门帧的取景火花（`0x4168D0`，LV2-2 也被这条修好）

原版快门例程 `0x432D10` 在打分之前先调 `0x4168D0`：它遍历整个敌机池（128 槽，步长
`0x4CC0`），只保留**非 boss**（控制字 bit1 为 0）、未隐藏、未处于宣言圈的敌机，再按
`位置 ± collisionSize/2`（`0x28DC`，缩放 0.5）与冻结取景框求交；每个命中目标连续发
**5 个** `0x41D460` 火花（`0x416D3F/0x416D5B/0x416D76/0x416D92/0x416DAE` 五连调用）。
每个火花消耗两组全局抽取（`0x41B4D0` 有符号单位 + `0x41B4A0` 单位），合计 4 次 16 位
推进。复刻原先没有这条路径，所以快门帧少抽 20×4 = 80 次。

LV3-1 第 249 tick 实测：该扫描返回 4 个目标，20 个火花，80 次抽取。补上之后该 tick 的
种子从 49997 之后的 49997 变成 53834，与原版一致；同时 LV2-2 在 tick 384 的随机流分叉
消失（复刻种子从 32372 变成原版的 21081），首处分歧后移到 tick 387。

## LV3-1 首处分歧（原版实测）

采样目录 `build/lv3-retail/`（`th095.exe` + `th095.dat` + 单个 `replay/th95_01.rpy`），
用 `tools/retail_trace.gdb` 改出的 `lv3-1.gdb`（种子 63060、输入 3975 tick）跑
`gdb -batch -x lv3-1.gdb` 得到 `lv3-1-trace.log`，再用
`python tools/replay_diff.py build/lv3-retail/lv3-1-trace.log build/lv3/ud31.trace.jsonl` 比较：

```
补取景火花之前: FIRST DIVERGENCE retail tick 250 (port tick 249): seed 53834 vs 49997
补取景火花之后: FIRST DIVERGENCE retail tick 341 (port tick 340): charge 0.07380 vs 0.06660
```

`retail tick 250` 就是处理完第 249 tick 后的状态，而第 249 tick 正是第一次快门
（`SHUTTER 249`、`PHOTO 249 base=3200 count=122 nearby=0 distance=1.61999369`）。
`break *0x432DF3` 读 `$eax` 得到该快门的取景目标数 4；在第 249..253 tick 上给
`0x41B470/0x41B4A0/0x41B4D0` 下断点统计抽取次数：

| tick | 16 位推进次数 | 来源 | 复刻 |
| ---: | ---: | --- | --- |
| 249（快门当帧） | 80 | 4 个非 boss 目标 × 5 火花 × 4 次 | 补前为 0，补后一致 |
| 252 | 488 | 122 个消弹火花 × 4 次 | 一致 |
| 253 | 1708 | 122 × 14 次（`0x43A2xx`，消弹爆点脚本） | 一致 |

消弹时序（快门 +3 / +4 帧）本来就对；缺的是快门当帧 `0x4168D0` 的取景火花。
`photograph()` 现在按同一条件补发这 5 个火花并消耗同样的抽取，第 249 tick 之后的种子
（53834 → 171）与原版逐 tick 相同。

### 已修：取景目标是五个充电道具，不是五个火花

`0x4168D0`（`PhotoRuntime.cpp` 的 `CountPhotoTargets`）对每个非 photo-target 目标连发
五次 `PhotoItemManagerView::Spawn`，`0x416D3F..0x416DAE` 五个调用点压的正是
`0xFFFFFFFF / 0xFFFF0000 / 0xFF00FF00 / 0xFF0000FF / 0xFF00FFFF` 五种固定色。
复刻原先按“五个 288 火花特效”处理，随机抽取数对得上（每个道具两次 16 位推进），
**但道具实体不存在**，于是那 20 颗道具永远不会被试吞掉：

```
改前: 首处分歧 retail tick 341, charge 0.0738 vs 0.0666, 之后永久少 0.0360(20 颗)
改后: 首处分歧 retail tick 461（boss 轨迹），charge 全程一致
```

`spawnChargeItem()` 现在被消弹掉落和取景掉落共用，抽签顺序保持
`signed → unit`，与 `0x41D460` 一致。

### 现在的首处分歧：`op 67` 的定时位移相位

`retail tick 461`：boss 位置 `(55.4453, 150.9308)` 不动，复刻已经移到 `(53.5432, 150.369)`，
即复刻整体早一帧。该移动来自脚本 3 在 `t=105` 的
`op 67 (duration=60, easing=4, speed=1)`，安装帧两者相同（该帧唯一一次抽取、
种子 `20135` 一致），差别只在安装当帧是否已经走了一步。

把 `move()` 的 mode 2 改成“先算进度、后计时”能让 tick 462/463 的位置对上
（`53.5432` vs `53.5433`），但会让 boss 的 `vx` 晚一帧更新，进而改变方向 ANM 脚本的
切换时机，种子流在 tick 461 之后立刻分叉 —— 所以**不能只改 `move()`**，需要先确定
`movementTimer` 的真实起点（`op 67` 安装时是 `duration` 还是 `duration-1`），
以及帧尾 ANM 抽取与 ECL 抽取的相对顺序。当前保持原样，误差是一整帧。

### 关于 `photoTargets[0]` 的位置字段

原版快照里 `photoTargets[0]` 的 `position`（`0x28A0`）是 `(0, 150.93)`，`worldPosition`
（`0x28F4`）是 `(55.45, 150.93)`；复刻的 `enemy.x/y` 对应后者，逐 tick 与原版一致，
之前按 `0x28A0` 比较得出的“轨迹分叉”是字段取错，不是模拟错误。变量 10082/10083 读
`worldPosition`，因此复刻直接复用 `enemy.x/y` 即可。

## 未解决

1. **`op 67` 定时位移的安装相位**：LV3-1 当前的首处分歧（retail tick 461，整帧偏移）。
   改 `move()` 会连带改变 boss 方向 ANM 的切换时机并使种子流分叉，需要先定
   `movementTimer` 的起点语义。
2. 取景掉的 20 颗道具已经能生成，但它们的**生成位置用的是 `enemy->position`（`0x28A0`）**，
   复刻只有 `worldPosition`；本次先按 `enemy.x/y` 落位，trajectory 逐 tick 与原版一致，
   只有 2 颗道具早一帧被吃（tick 341，自 tick 342 起重新一致），暂记为已知残差。
3. **逐子弹评分偏高**：原版同一快门 `base=3200`（122 弹），三个 tick 后加到 20410；
   复刻同一次快门只算到 16440，需要核对 `bulletScript(type,color)` 与 sprite 宽度。
4. **LV3-3/3-5/3-8 仍在 400~800 tick 阵亡**，尚未采样原版基线，首处分歧未知。
5. 复刻的等待值仍是 float 比较，原版比较 16 位整数（`thread+160`），`timeScale != 1`
   的窗口尚未验证（与 LV2 遗留项相同）。

## 回归门槛

```powershell
cmake --build build --config Release -j 6
ctest --test-dir build -C Release --output-on-failure
.\build\th95.exe --verify build\th095.dat
```

本轮改动后 LV1 六关（`ud11`..`ud16`）与 LV2-1（`ud21`）仍是登记分数、照片数、
输入 tick 数和 `unsupported=0` 全对。LV2-2 的随机流分叉从 tick 384 后移到 tick 387
（tick 384 的种子已经和原版 `21081` 一致），LV2-3..LV2-6 维持原状态。

## Shared laser module acceptance (2026-11-25)

This entry supersedes the earlier statement that opcodes 145/146/147 are
unsupported. All eight sampled LV3 replays now report `unsupported=0` and
`fault=false`. They are still **not replay-aligned**: the known charge timing,
photo scoring and unsampled retail baselines remain unresolved.

### Implementation scope

- `src/scenes/level_sim_laser.cpp`: shared straight/aimed/rotating laser spawn,
  masked integer/float operands, numeric arithmetic, growth, travel, endpoint
  bounds, terminal distance, rotation, target following, duration state machine,
  player AABB, and body/tail ANM updates.
- `src/scenes/level_sim.hpp`: laser state, storage, read-only accessor, private
  services, and a laser collision-source kind. The existing angle normalizer
  is shared as a private static service.
- `src/scenes/level_sim_vm.cpp`: three thin dispatch cases; existing opcode
  cases are unchanged. The angle helper is exposed to the shared laser module
  and its single-precision additions/subtractions use `numeric`.
- `src/scenes/level_sim_tick.cpp`: update lasers after the enemy VM loop and
  before bullets, gated by `!shutterFrozen`; feed laser hits to the existing
  death block, including its 32 calls to `random()`.
- `src/scenes/level_sim.cpp`: clear owned lasers on restart.
- `src/formats/anm.hpp`: small setters for local position, additive blending
  and render mode. The body uses a half-length displacement with the existing
  centered sprite renderer to reproduce the retail rear anchor; the screen
  offset remains `(320+x, 16+y)`.
- `src/scenes/level_render.cpp`: draw body/tail after bullets on `body.layer()`
  with `drawLegacyRaster`, before effects.
- `src/sim/replay_trace.cpp`: add `lasers` to tick rows and identify laser
  collision sources.
- `CMakeLists.txt`: include the new module in `TH95_SIM_SRC` for both executables.

There are no mission branches, new ANM loads, or changes to `photograph()`,
bullet erasure, item behavior, or existing death RNG consumption. Both laser
ANMs reuse `m_bulletAnimations`, bind the global seed before `start(..., false)`,
and use the catalog body script plus `color+0xC2` for the tail. The focused
checks observed no seed consumption while spawning/updating either laser kind.

### 1. Build, CTest and archive verification

Commands executed from the project root:

```powershell
cmake --build build --config Release -j 6
ctest --test-dir build -C Release --output-on-failure
.\build\th95.exe --verify build\th095.dat
```

Actual output excerpts (all three exit codes were 0):

```text
[ 12%] Built target th95-core
[ 38%] Built target th95-baseline
[100%] Built target th95

1/7 Test #1: replay-lv1-1 .....................   Passed    0.36 sec
2/7 Test #2: replay-lv1-community-1 ...........   Passed    0.20 sec
3/7 Test #3: replay-lv1-community-2 ...........   Passed    0.20 sec
4/7 Test #4: replay-lv1-community-3 ...........   Passed    0.26 sec
5/7 Test #5: replay-lv1-community-4 ...........   Passed    0.23 sec
6/7 Test #6: replay-lv1-community-5 ...........   Passed    0.26 sec
7/7 Test #7: replay-lv1-community-6 ...........   Passed    0.26 sec
100% tests passed out of 7
Total Test time (real) =   1.79 sec

-- verified: exact=262 mismatch=0 total=262
```

The initial CTest attempt skipped `replay-lv1-1` because
`build/replay/th95_01.rpy` had SHA-256
`a5c815ffb279960d29b296b4e806e68e039790211be02dffce7d1d77c02311e1`,
not the hash required by the existing test. That file was preserved at
`build/lv3/laser-before/test-fixture-th95_01.rpy`. The matching existing fixture
from `build/lv1-retail-observation/replay/th95_01.rpy` was copied to the test
location; its hash is
`64d0caaf2d6da353399f8515c0a9a28d0895e03432a4320dbc4b0ae88c981d14`.
The final CTest run above executed all seven tests, with no skips. Test sources,
expected hashes and assertions were not changed by this laser work.

Full logs: `build/lv3/laser-build.log`, `laser-ctest.log`, `laser-verify.log`.

### 2. LV1/LV2 regression

The pre-change executable was built first, and each of the seven replays was
run into `build/lv3/laser-before/udXX.jsonl`. The final executable was then run
with the requested command pattern:

```powershell
.\build\th95.exe --replay-trace "th95样本\全通关REPLAY\th95_ud11.rpy" build\lv3\regress\ud11.jsonl build\th095.dat
# Repeated for ud12, ud13, ud14, ud15, ud16 and ud21.
```

Every JSONL row equals the pre-change row after removing only the newly added
`lasers` field. This includes seeds, all shutter events, inputs, counters,
continuous state and the final summary, rather than only final scores.

| Replay | Score | Photos | Consumed/input ticks | Unsupported | Full trace unchanged |
| --- | ---: | ---: | ---: | ---: | --- |
| ud11 | 24150 | 3/3 | 2178/2178 | 0 | true |
| ud12 | 24080 | 3/3 | 2125/2125 | 0 | true |
| ud13 | 29240 | 5/5 | 3952/3952 | 0 | true |
| ud14 | 53360 | 4/4 | 2896/2896 | 0 | true |
| ud15 | 84240 | 5/5 | 2895/2895 | 0 | true |
| ud16 | 62590 | 5/5 | 3544/3544 | 0 | true |
| ud21 | 49470 | 5/5 | 4849/4849 | 0 | true |

All seven ended with `stop=input_exhausted`, `cleared=true`, `dead=false` and
`fault=false`; their scores equal their replay headers' recorded scores.

### 3. LV3 unsupported coverage

All eight commands used `th95_ud31.rpy` through `th95_ud38.rpy`, with outputs
`build/lv3/ud31.trace.jsonl` through `ud38.trace.jsonl`. Each command exited 0.
`outcome` below is the simulation stop reason, not proof of a retail match.

| Scene | Consumed/input ticks | Score | Photos | Peak lasers | Unsupported | Stop / cleared / dead |
| --- | ---: | ---: | ---: | ---: | ---: | --- |
| LV3-1 | 1151/3975 | 36630 | 2/5 | 0 | 0 | outcome / false / true |
| LV3-2 | 2456/2456 | 0 | 3/5 | 164 | 0 | input_exhausted / false / false |
| LV3-3 | 529/2016 | 11770 | 1/5 | 0 | 0 | outcome / false / true |
| LV3-4 | 1029/3077 | 26540 | 2/6 | 6 | 0 | outcome / false / true |
| LV3-5 | 371/2394 | 4670 | 1/5 | 0 | 0 | outcome / false / true |
| LV3-6 | 3094/3094 | 16220 | 7/7 | 146 | 0 | input_exhausted / true / false |
| LV3-7 | 1609/3764 | 32040 | 2/5 | 0 | 0 | outcome / false / true |
| LV3-8 | 728/2097 | 4500 | 1/4 | 12 | 0 | outcome / false / true |

No laser was observed before the sampled LV3-5 replay stopped. The actual
sampled laser coverage is LV3-2/4/6/8. Removing unsupported diagnostics alone
does not establish that photo scoring, laser erasure or full-stage timing is
aligned; no scoring/erasure change was attempted here.

### 4. LV3-1 first-divergence boundary

```powershell
python tools/replay_diff.py build/lv3-retail/lv3-1-trace.log build/lv3/ud31.trace.jsonl
```

Actual output (exit code 1, as expected for an existing divergence):

```text
FIRST DIVERGENCE retail tick 461 (port tick 460): boss 55.44529 vs 53.54316
```

The boundary is now later than the pre-laser tick 341. The remaining one-frame
offset comes from `op 67`'s timed polar displacement: the installation frame
matches (single draw, seed 20135), but the port applies the first step on that
same frame. Making `level_sim_actor.cpp` evaluate progress before advancing
`moveTime` fixes the position to 0.02 px yet shifts the boss's `vx`, which
changes its direction ANM script and desynchronises the seed stream at tick 461,
so the ordering of the ANM draw against the ECL draw has to be settled first.
The first collision is now the bullet collision at port 1120, stop after 1151.

### Focused laser checks and artifacts

An additional native fixture, `build/lv3/laser_checks.cpp`, was compiled against
the built shared simulation objects and run with the extracted retail
`build/audit-lv2/bullet.anm`. It exited 0:

```text
PASS: 145/146 masks, shot offset, aimed normalization, growth/clamp, terminal distance, bounds, ANM and RNG
PASS: 147 state boundaries, zero durations, angular wrap, scaled movement, unit timer, follow target, shutter freeze and restart
PASS: rotated AABB, inclusive endpoints, width gates, startup/fade immunity, shared death event/sound and exact 32-draw RNG stream
```

In particular, a forced laser death advances the global 16-bit seed exactly
64 times (32 calls to the existing two-step `random()`), emits one death sound,
increments `collisionEvent` once, and sets `timeScale=0.5f` in the common block.
Noncollision laser spawn/update leaves seed 777 unchanged in the fixture.

The machine-readable acceptance report is `build/lv3/laser-acceptance.json`;
its `errors` array is empty. `build/lv3/laser_acceptance.py` reproduces the
build, all seven CTests, archive verification, seven full-trace regressions,
eight LV3 traces and the retail first-divergence check. Additional logs are
`laser-checks.log`, `laser-replay-diff.log` and `laser-udXX.log` in that directory.

### Remaining unresolved work

1. LV3-1 charge/item pickup timing still diverges at retail tick 341
   (port tick 340). This laser change does not alter item logic.
2. Per-bullet photo scoring remains too high; the script/sprite-width and
   score contribution measurements still need alignment with retail.
3. LV3-3/5/8 retail baselines are still unsampled, so their first divergences
   are unknown. Their current consumed-tick counts are not full replay clears.
4. The earlier float-vs-16-bit ECL wait comparison concern remains unverified
   in fractional-time windows.
