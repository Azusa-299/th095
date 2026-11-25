# LV4 录像对照（历史排查记录）

> 下文保留早期未对齐时的证据，不代表当前状态。2026-11-25 的完整回归已覆盖
> LV1—LV4 共 29 场；当前结果、容差、原版基线及视觉差异见
> [LV1—LV4 录像对齐报告](lv1-lv4-replay-alignment.md)。

LV4 九个场景使用 `th95样本/全通关REPLAY/th95_ud41.rpy` 至 `ud49.rpy`（原版日版 1.02a）。
对照方法、判定门槛与术语见
[关卡添加与录像对齐](skills/add-level-replay-alignment/SKILL.md)。

## 当时结论

**LV4 九个场景都还没有录像对齐。** 场景登记、`LevelProfile`、资源加载和照片要求在
九个场景上都能解析（`--verify` 262/262、`fault=false`），本轮修掉了两个缺失的算术
opcode 和一处玩家坐标量化时机，LV4-1 的首处分歧从 tick 259 后移到 tick 376。但九个
场景在“全通关”录像里仍然提前阵亡，因此不能宣称分数或通关。

| 场景 | 录像 | mission | 输入 tick | 登记分数 | 复刻结果 | unsupported | 首处分歧 |
| --- | --- | ---: | ---: | ---: | --- | ---: | --- |
| LV4-1 | `th95_ud41.rpy` | 30 | 4068 | 51990 | tick 927 阵亡、1/4 张、12460 分 | 0 | tick 376（异步线程随机抽取晚一帧） |
| LV4-2 | `th95_ud42.rpy` | 31 | 6600 | 108680 | tick 544 阵亡、1/6 张、5810 分 | 18 | tick 133（同帧 406 vs 16 次轮转） |
| LV4-3 | `th95_ud43.rpy` | 32 | 2580 | 107740 | tick 2327 阵亡、4/5 张、44100 分 | 0 | tick 808（快门后随机流） |
| LV4-4 | `th95_ud44.rpy` | 33 | 3620 | 94850 | tick 1655 阵亡、3/6 张、57560 分 | 39 | tick 1625（结算前随机流） |
| LV4-5 | `th95_ud45.rpy` | 34 | 2606 | 144030 | tick 622 阵亡、1/5 张、5520 分 | 176 | tick 133（同帧 130 vs 0 次轮转） |
| LV4-6 | `th95_ud46.rpy` | 35 | 2553 | 132550 | tick 674 阵亡、1/6 张、19850 分 | 7 | tick 644 |
| LV4-7 | `th95_ud47.rpy` | 36 | 4345 | 101060 | tick 275 阵亡、0/6 张、0 分 | 32 | tick 133（同帧 2100 vs 20 次轮转） |
| LV4-8 | `th95_ud48.rpy` | 37 | 2362 | 96900 | tick 1791 阵亡、4/6 张、22020 分 | 0 | tick 548（快门消弹帧） |
| LV4-9 | `th95_ud49.rpy` | 38 | 3032 | 80050 | tick 552 阵亡、0/5 张、0 分 | 7 | tick 522 |

`unsupported` 只剩三类：`op 151`/`op 119`/`op 152`（LV4-2、LV4-5、LV4-7）和
`op 118` 的回调 2/3/4/5（LV4-4、LV4-6、LV4-9）。

## 本轮改动

全部以 `th095.exe`（JP 1.02a）反汇编为依据，跳转表在 `0x40F843`，索引 `opcode-1`。

### 1. `op 11` 整数就地减法（`0x40941E`）

```asm
0040941E  movzx edx, word ptr [ecx+0Ah]   ; mask
00409425  and   edx, 2                    ; operand 1 是否间接
0040942A  ...   call sub_40FAE0           ; 读变量
0040944C  push  0 / push mask
00409456  lea   edx, [ecx+0Ch]            ; operand 0
0040945F  call  sub_410300                ; 解析目标指针
00409470  mov   eax, [edx]
00409472  sub   eax, [ebp+var_5C0]
0040947E  mov   [ecx], eax
```

即 `dest = dest - operand1`（整数）。`ecl7_a` 脚本 4 每轮用它递减计数，原先每处都记
未支持指令，LV4-1 的 `unsupported` 从 23 降到 0。

### 2. `op 14` 整数就地取模（`0x40968D`）

同一段形状，但用 `idiv` 并把**余数**写回：`dest = dest % operand1`。它和已实现的
`op 24`（二元取模）不是同一条指令，`ecl7_b` 的弹幕计数用的是这一条；LV4-4 的
`unsupported` 从 1199 降到 39。

### 3. 玩家坐标每帧量化（`0x42F190`）

原版玩家更新在**每一帧**都做这两步，无论是否在瞄准状态、是否处于快门冻结：

```c
*(float *)(this + 7728) += *(float *)(this + 1020);       // vx * 全局速度系数
*(float *)(this + 7732) += *(float *)(this + 1024);
*(float *)(this + 7728) = floor(*(float *)(this + 7728) * 100.0) / 100.0;
*(float *)(this + 7732) = floor(*(float *)(this + 7732) * 100.0) / 100.0;
// 之后才是 ±184 / 32..436 的钳位
```

方向在瞄准态（`player+7740 == 1`）被清零、快门期由 `player+10776` 把步长缩到 0，
但**量化本身仍会执行**，而且 `floor` 内的乘法是 **float32**：

| 值 | `value * 100.0f` | `floor` | 结果 |
| --- | --- | --- | --- |
| `117.669998` | 四舍五入到 `11767.0` | 11767 | `117.67`（不变） |
| `320.359985` | `32035.998` | 32035 | `320.35`（少 0.01） |

复刻原先只在“发生移动”的分支里量化，所以 LV4-1 在 tick 258 进入瞄准后坐标停在
`320.36`，原版在同一帧落到 `320.35`。改成每帧量化（瞄准态和快门冻结分支同样执行）
后，LV4-1 的首处分歧从 retail tick 259 后移到 tick 376。

### 4. `--replay-trace` 的诊断转储

`TH95_DIAG_DEBUG=1` 时把 `simulation.diagnostics()` 和 ANM 侧共享的
`vm::sink()` 快照打到 stderr（`DIAG` / `ANMDIAG` 行）。ANM 的缺项原先不进入
`summary.unsupported`，只看摘要会漏掉整类问题。

## 原版基线采样

沿用 LV2/LV3 的方法：独立目录放 `th095.exe` + `th095.dat` + 单份 `replay/th95_01.rpy`，
在录像输入喂入函数 `0x434830` 上按种子过滤逐 tick 打印
（`tools/retail_trace.gdb`，按场景替换 `$seed` / `$endTick`）。本轮采样目录
`build/lv4-retail/`，日志 `lv4-<NN>-trace.log`。

新增一个可选的**抽取计数**列：`0x4BE20C` 是种子结构 `0x4BE208` 的 16 位轮转计数器，
把它附在每行末尾就能得到每帧的抽取次数（`lv4-1-count.gdb` /
`lv4-42-count.gdb`，日志 `lv4-*-count.log`）。配套工具：

```powershell
python tools\replay_diff.py build\lv4-retail\lv4-1-count.log build\lv4\ud41.trace.jsonl --draws
```

`--draws` 用原版的计数列和复刻逐行种子反推出的轮转次数逐帧对比，遇到种子流分叉时
报告结束帧。

## 首处分歧：LV4-1（tick 376）

```
python tools\replay_diff.py build\lv4-retail\lv4-1-trace.log build\lv4\ud41.trace.jsonl
FIRST DIVERGENCE retail tick 376 (port tick 375): seed 32033 vs 45005

python tools\replay_diff.py build\lv4-retail\lv4-1-count.log build\lv4\ud41.trace.jsonl --draws
frame 375 ends the aligned seed stream: retail 10 rotations to 32033, port 8 to 45005
```

第 375 帧原版做了 10 次 16 位轮转，复刻只做 8 次；第 376 帧原版 0 次、复刻 2 次。
差额是**同一个** `op 7` 随机角（`ecl7_a` 脚本 4，`offset 0x430`，写 `10008f = 10065f`），
复刻晚一帧执行：`TH95_RNG_DEBUG` 只在 `frame=377` 看到这一条
`ECLRNG ... script=4 op=7 off=1072`。

脚本 3 在 `t=15` 用 `op 117`（`0, 4`）拉起异步线程 0，脚本 4 在该线程的 `t=0`
读随机角、`t=7` 立刻 `op 53` 返回。因此这条 1 帧差等价于**异步线程的首次执行时机**
差一帧，和 LV3 遗留的“`op 67` 安装相位”属于同一类问题：需要先确定帧尾
（ANM 推进、插值器、回调）与 ECL 主循环的相对顺序。

## 首处分歧：LV4-2/5/7（tick 133）

三个 `ecl9_*` 场景都在同一 tick 分叉，且都是“同一帧的抽取预算差一个数量级”：

| 场景 | 第 132 帧原版轮转 | 复刻 | 差值 |
| --- | ---: | ---: | ---: |
| LV4-2（`ud42`） | 406 | 16 | 390 |
| LV4-5（`ud45`） | 130 | 0 | 130 |
| LV4-7（`ud47`） | 2100 | 20 | 2080 |

```
python tools\replay_diff.py build\lv4-retail\lv4-42-count.log build\lv4\ud42.trace.jsonl --draws
frame 132 ends the aligned seed stream: retail 406 rotations to 43463, port 16 to 55112
```

第 132 帧复刻的 `SPAWN` 只有 3 个脚本 6 敌机（`ecl9_a` 脚本 6）：

```
t=0 op= 54 9      ; 敌机 ANM 槽 0 <- enm9.anm 脚本 9（3 条指令，无抽取）
t=0 op=151 0, 8   ; 挂一个独立 ANM 对象（脚本 8）
t=0 op=112 7
t=0 op=119 6      ; 注册每帧回调 6
t=0 op= 65 10008f, 0.8f
t=300 op= 1
```

用 GDB 在第 132 帧上给 `0x41B4D0`（有符号单位随机）打断点统计调用者，195 次来自
`0x441710`，1 次来自 `0x43A600`。追下去：

- `0x43A600`（敌机 ANM 推进）在 **ANM opcode `0x43`/67** 的 case 里调用 `0x441710`，
  条件是 `((flags >> 22) & 0xF) == 0xA`。
- `0x441710` 初始化一个 0x4B0 字节的 31 粒子环（`sub_441A10` / `sub_441D70` 每帧更新），
  初始化过程本身消耗 **195 次有符号随机 + 6 次单位随机**。
  两个每帧回调（`0x441A10`、`0x441D70`）只用 `cos/sin`，**不抽随机**。

复刻的 ANM `case 67` 只保存 `m_flags` 的 22..25 位，没有这条“生成粒子环”的副作用。
LV4-2 的 406 次轮转正好由“195 次有符号 + 6 次单位 + 1 次 ANM 抽取”的 203 次
`random()` 解释，因此该场景的差值**已定位到这条路径**。LV4-5（130）和
LV4-7（2100）的差值量级不同，说明它们触发的是同一分支的不同 `op 67` 参数
（或另外的漏抽路径），尚未逐个核实调用者，只确认了“同一 tick、同一类原因”。

## 已定位但未实现的 VM 能力

### `op 151` / `op 152` / `op 119`（`0x40F0F8` / `0x40F219` / `0x40C484`）

- `op 151 (slot, scriptIndex)`：把 `enemy+0x28F4` 与 `enemy+0x2924` 两个向量相加，
  经 `0x4186D0` 换成屏幕坐标（`+128+192`、`+16`），再 `sub_445060` 新建
  0x2CC 对象、`sub_404B80` 从 `[bank+4][scriptIndex]` 起一个 ANM 脚本，最后把
  `sub_444D10` 分配的递增 id 写进 `enemy+0x2D4 + slot*4`。
- `op 152 (slot, value)`：用该 id 在全局链表里找回对象（`sub_445110`），
  把 `u16 value` 写到对象 `+0x22E`。
- `op 119 (index)`：`index >= 0` 时把 `funcs_40C478[index]` 和当前指令指针写进
  `thread+0x10 / +0x14`；`index < 0` 清零。帧尾（`0x408E70` 的 `LABEL_993`）
  在**插值器之前**调用它：`if (thread->fn) fn(actor, thread->command)`。

回调 6（`0x413AA0`，LV4-2/5/7 用的就是它）每帧做两件事：

```c
d2 = (playerY - actor[0x28A4])^2 + (playerX - actor[0x28A0])^2;
if (d2 >= 1024 && d2 < 4096) player[10776] = (d2 - 1024) / 3072 * 0.75 + 0.25;
else if (d2 < 1024)          player[10776] = 1.0f;
// 然后把 id 对应的对象位置更新到 actor 的屏幕坐标
```

`player+10776` 正是 `0x42F190` 里乘在移动步长上的那个系数（复刻目前用
`m_shutterHold` 的 0/1 近似表达它），也就是“离 boss 越近走得越慢”。
要实现它必须先把 `actor+0x28A0`（局部位置）与 `actor+0x28F4`（世界位置）两个字段
的关系确认清楚，复刻现在只维护后者。

### `op 118` 的回调 2..5（`0x4134A0` / `0x413620` / `0x413750` / `0x413990`）

四个回调都是“重挂子弹/敌机 ANM”：遍历 1600 槽的对象池（步长 1628），
按 `[+0x330] == thread[0x60]` 过滤（回调 2/4）或不过滤（3/5），
用 `sub_404C60([+0x656], arg)`（+16/+0）算出脚本号后 `sub_404B80` 重起，
并翻转 `+0x22C` 的 bit1/bit2、把 `u16` 2/3 写进 ANM 对象 `+0x22E`。
复刻的子弹对象没有等价字段，需要先建立 `[+0x330]` 这个分组键的语义。

## 其他观察

- LV4-4 的最后一次快门（tick 1624 前后）与 LV4-8 的快门消弹帧（tick 548）都是
  “子弹数、消弹火花和分数”三者一起分叉，和 LV3 遗留的“逐子弹评分偏高”是同一个
  待查项，不属于 LV4 独有的问题。
- 原版采样里 `photoTargets[0]->worldPosition.x` 在 LV4-1 从 tick 3 起就是 `nan`，
  这个字段在无 boss 时不可作为对照量；比对时只看 seed / 玩家 / 相机 / charge /
  `cameraState` / remaining。

## 回归门槛

```powershell
cmake --build build --config Release -j 6
ctest --test-dir build -C Release --output-on-failure     # 7/7，无跳过
.\build\th95.exe --verify build\th095.dat                 # exact=262 mismatch=0
```

本轮改动后，LV1 六关（`ud11`..`ud16`）、LV2 六关（`ud21`..`ud26`）和 LV3 八关
（`ud31`..`ud38`）共 20 条 trace 与改动前**逐行完全相同**（含种子、快门、输入、
计数器、连续状态与 summary），不是只比分数字。其中 LV1 六关与 LV2-1 仍是登记分数、
照片数、输入 tick 数和 `unsupported=0` 全对。

`build/replay/th95_01.rpy` 曾被替换成另一份录像（SHA-256 `0c9bdd…`），导致
`replay-lv1-1` 被跳过；本轮把 `build/lv1-retail-observation/replay/th95_01.rpy`
（`64d0caaf…`）放回测试位置，7 个测试全部实跑，原文件备份在
`build/lv4/preserved-th95_01-0c9bdd.rpy`。

## 下一步顺序

1. ANM `op 67` 的 0xA 分支：建立粒子环对象（初始化 195 + 6 次抽取，帧尾不抽取）。
   这是 LV4-2/5/7 的入场分歧，先修它再谈别的。
2. ECL 帧尾顺序：异步线程首次执行的相位（LV4-1 tick 376），与 LV3 的
   `op 67` 安装相位一起定位。
3. `op 119` 回调 6 + `player+10776` 移动系数：需要先确认 `actor+0x28A0`。
4. `op 151/152` 的独立 ANM 对象与 `op 118` 回调 2..5 的 ANM 重挂。
5. 快门消弹/逐子弹评分的公共差异（LV3 遗留项 2、3）。
