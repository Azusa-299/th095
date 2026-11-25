# LV2 录像逐帧对照（历史排查记录）

> 下文保留早期未对齐时的证据，不代表当前状态。2026-11-25 的完整回归已覆盖
> LV1—LV4 共 29 场；当前结果、容差、原版基线及视觉差异见
> [LV1—LV4 录像对齐报告](lv1-lv4-replay-alignment.md)。

LV2 六个场景使用 `th95样本/全通关REPLAY/th95_ud21.rpy` 至 `ud26.rpy`（原版日版 1.02a、
`th095.dat` 262 条资源全部长度匹配）。对照方法、判定门槛与术语见
[关卡添加与录像对齐](skills/add-level-replay-alignment/SKILL.md)。

## 当时结论

只有 **LV2-1 已录像对齐**。其余五个场景在复刻版里玩家被子弹击中死亡，原版同一录像是全
通关，因此都处于“未对齐”状态，不能宣称胜负与分数。

| 场景 | 录像 | 输入 tick | 登记分数 | 复刻结果 | 首处分歧 |
| --- | --- | ---: | ---: | --- | --- |
| LV2-1 | `th95_ud21.rpy` | 4849 | 49470 | 全消费、5/5 张、49470 分 | 无（前 1698 tick 与原版逐 tick 一致；`fault=0`、`unsupported=0`） |
| LV2-1（内置 demo） | `demo0.rpy` | 2330 | 46530 | 全消费、5/5 张、46530 分 | 无 |
| LV2-2 | `th95_ud22.rpy` | 2132 | 55090 | tick 697 阵亡、1/4 张、1990 分 | tick 384（脚本 9 的抽取） |
| LV2-3 | `th95_ud23.rpy` | 3703 | 82140 | tick 1563 阵亡、2/5 张、20990 分 | 未采样 |
| LV2-4 | `th95_ud24.rpy` | 2396 | 41480 | tick 578 阵亡、1/4 张、2510 分 | 未采样（wait 修复未改变） |
| LV2-5 | `th95_ud25.rpy` | 1817 | 104540 | tick 1343 阵亡、3/5 张、20700 分 | 未采样 |
| LV2-6 | `th95_ud26.rpy` | 2872 | 80280 | tick 2524 阵亡、2/5 张、3560 分 | 未采样 |

LV2 六个场景的 ECL 都能加载，`unsupported=0`、`fault=false`：缺的不是 opcode 或变量，
而是**执行时序**。LV2-1 在原版前 1698 tick 上种子、玩家、相机、charge、`cameraState`
全部相同（原版采样在 tick 1699 因播放进程退出中断），录像也以 5/5 张、49470 分全消费收
尾，说明资源表、`LevelProfile`、照片规则和 bullet/敌机的公共模块对 LV2 本身可用。

## 原版基线采样方法

原版无法直接导出 JSONL，用 GDB 在独立目录从 Replay 浏览器加载指定录像，并在录像输入
喂入函数 `0x434830` 上按种子过滤，逐 tick 打印状态（脚本见 `tools/retail_trace.gdb`）：

```powershell
# 目录里只放一份目标录像，命名为 th95_01.rpy，浏览器默认选中它
Copy-Item th95样本\全通关REPLAY\th95_ud22.rpy build\lv2-retail\replay\th95_01.rpy
gdb -batch -x tools\retail_trace.gdb   # 输出 TICK <序号> <种子> ... 到零售日志
.\build\th95.exe --replay-trace build\lv2-retail\replay\th95_01.rpy build\lv2\ud22.trace.jsonl build\th095.dat
python tools\replay_diff.py build\lv2-retail\lv2-trace.log build\lv2\ud22.trace.jsonl
```

原版日志记录的是“该输入 tick 执行前”的状态，所以原版 TICK *N* 对应复刻 trace 的第
*N-1* 行。首次出现种子、玩家、相机或 `cameraState` 不同的 tick 就是分歧点；后续分数不
再作为依据。

## 已修复（原版实测依据）

### 1. 方向键优先级（`0x42F190`）

原版把方向位翻成八个状态的顺序是固定链：上+左、下+左、上+右、下+右、下、上、左、右。
同时按住左右时**左优先**，同时按上下时**下优先**，反向组合仍然斜向移动而不是互相抵消。
复刻原来按“右优先、下优先”的单轴判断，LV2-2 tick 109 起玩家 X 就与原版相差 3.25。

修复：`level_sim_tick.cpp` 按原版链条选择方向。该规则同时作用于瞄准状态（同一函数在
状态分派前算出方向）。

### 2. 敌机 ANM 由模拟层推进（`0x416290` → `0x43A600`）

原版每个敌机的 ANM 对象就放在敌机槽里（`enemy+8`），在**该敌机的 ECL VM 执行完之后**
推进一次，随机指令从全局 16 位种子 `word_4BE208` 取数（`0x43A600`/`0x43A1B0`，只有带
`0x40000000` 标志的动画才用对象自己的流）。复刻把敌机 ANM 放在渲染层、每帧独立推进，
并用私有 32 位种子，于是原版每 tick 的随机抽取数比复刻多，种子必然分叉。

修复：`LevelSimulation::Enemy` 持有 `visual`，模拟层在 `run()` 之后推进它并绑定全局种子
（`AnmAnimation::bindGlobalSeed`），渲染改用 `enemy.visual`。重启动画走
`start(..., advanceOnStart=false)`，对应原版 `0x43A0C0` 只回卷脚本指针。

验证：LV1-4（`th95_ud14.rpy`，种子 13770）现在与原版 **2895 tick 逐 tick 完全一致**
（种子、玩家、相机、charge、cameraState），此前只能保证分数一致；LV1 六关分数仍与登记
分数逐关相同。

## 已修复（二）：`op 2` 等待与线程时钟

### 3. `wait N` 在设定的那一 tick 就消耗一步（`0x408EE0` / `0x408f8d`）

原版 `0x408E70` 的指令循环用 `goto LABEL_992` 结束一条指令后并不是跳出整个循环，而是
回到线程循环头 `loc_408EE0`；循环头才读等待计数器：

```asm
0x408ee0 ...            ; 线程循环头（每线程一次，含异步线程）
0x408f8d mov edx,[ecx+280Ch]   ; thread
0x408f93 mov eax,[edx+0A0h]    ; wait 计数器
0x408f9f cmp eax,0
0x408fa6 jle 0x409018          ; 计数 <= 0 才继续执行指令
0x408fda call sub_41B830       ; 否则 wait -= timeScale
0x40900e call sub_41B830       ; 脚本时钟同样回退一步，末尾再加回来 → 冻结
```

所以 `op 2` 设好计数器后当帧就会被循环头消耗一步：`wait 2` 只跳过 **1** 个 tick。复刻原来
在 `case 2` 里直接 `return`，等于让 `wait 2` 跳过 2 个 tick。

原版实测（`th95_ud22.rpy`，GDB 在 `0x434830` 上逐 tick 读 `thread+160`）：

| tick | 132 | 133 | 134 | 135 | 136 | 137 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 敌机槽 E1 的 wait | 0 | 1 | 0 | 1 | 0 | 1 |

E1 每 2 tick 开一次火（开火帧 wait 采样为 0），也就是 `wait 2` = 周期 2 tick。

### 4. 等待中的 tick 不推进脚本时钟

原版在等待分支里对脚本时钟做一次 `sub_41B830(&thread+4, -1)`，函数末尾再用
`sub_41B8A0(&thread+4)` 加回同一个步长，净效果是**时钟冻结**。复刻原来每个 tick 无条件
`thread.time += timeScale`，等待期间时钟照样走，`t=4` 之类的定时指令相位会整体偏移。

这两处必须一起改：只改第 3 条会让 LV1-4（`th95_ud14.rpy`）在 tick 144 出现随机流分歧，
补上第 4 条后 LV1-4 恢复 **2895 tick 逐 tick 一致**（53360 分，与登记分数相同），LV1 六关
分数也全部回到登记值。LV2-1 仍是前 1698 tick 无分歧、49470 分。

## 已修复（三）：快门帧的取景火花

### 5. `0x4168D0` 的取景目标火花没有被复刻

原版快门例程 `0x432D10` 在打分前先调 `0x4168D0`：遍历敌机池，只保留**非 boss**、未隐藏、
不在宣言圈的敌机，按 `位置 ± collisionSize/2` 与冻结取景框求交，每个命中目标连发 5 个
`0x41D460` 火花（`0x416D3F/0x416D5B/0x416D76/0x416D92/0x416DAE`），每个火花消耗
`0x41B4D0` + `0x41B4A0` 两组全局抽取，共 4 次 16 位推进。

复刻原先没有这条路径，快门帧少抽了“非 boss 目标数 × 20”次。补上之后：

- LV2-2 tick 384 没有再分叉（种子 `21081`，与原版相同），首处分歧后移到 tick 387；
- LV1 六关与 LV2-1 的分数、照片数、输入 tick 数、`unsupported` 全部不变。

因此原先怀疑的“`op 38` 掩码语义”不是 LV2-2 的原因。

## 未解决

- LV2-2 现存首处分歧在 tick 387：tick 384 的取景火花补齐后已与原版一致（见上一节），
  387 起的差异还需要重新采样原版确认。
- LV2-4 的首处分歧与 wait 无关（修复前后都是 tick 578），尚未采样原版基线。
- 复刻的等待值仍是 float 比较，原版比较的是 16 位整数（`thread+160`）；`timeScale != 1`
  的窗口里两者可能不同，尚未验证。

## 回归门槛

```powershell
cmake --build build --config Release -j 4
ctest --test-dir build -C Release --output-on-failure    # LV1-1 与六个社区样本
.\build\th95.exe --verify build\th095.dat
python tools\replay_diff.py build\lv2-retail\lv2-2-trace.log build\lv2\ud22.trace.jsonl
```

`TH95_RNG_DEBUG=1` 让 `--replay-trace` 额外把每次 ECL 随机抽取（tick、敌机 id、脚本、
变量 id）和每次敌机生成打到 stderr，用于把复刻的抽取顺序与原版 GDB 采样对齐。
