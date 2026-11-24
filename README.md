# th95 — 东方文花帖（TH095）移植

当前处于测试还原阶段

C++17 / Win32 / Direct3D 9 的原生移植：以原版 `th095.exe` 的运行行为为准，直接读取原版 DAT，不修改或重新打包原版资源。当前已接入启动、标题、Help、Mission Select、Music Room、Option、成绩与录像，以及六个 LV1 场景的照片、弹幕、碰撞、退场及结算画面。

## 未完成

- [] lv2 场景的照片、弹幕、碰撞、退场及结算画面等等问题修复
- [] lv2 以及后续 lv 关卡实现
- [ ] LV1 录像画面的逐像素对照，含入场、瞄准、照片和结算
- [] option 以及及其窗口功能未完全审计
- [] 进入scene是入场动画背景有异常
- [] 敌人行为，弹幕，某些贴图效果未审计
- [] 主页面挂机显示zun录像功能
- [] 其他未知问题

## 启动

本次生成的程序是 `build/th95.exe`。文件应这样放置：

```text
build/
  th95.exe
  th095.dat     原版主资源归档
  thbgm.dat     原版独立音乐数据，标题 BGM 需要它
```

直接启动 `build/th95.exe`。优先在 EXE 同目录寻找 `th095.dat`，其次在当前工作目录寻找；音乐从所选主归档的同目录读取。`th095c.dat` 是另一个主归档，可用 `--dat` 单独指定，不是补丁归档。

```powershell
.\build\th95.exe
.\build\th95.exe --dat build\th095c.dat
.\build\th95.exe --list build\th095.dat
.\build\th95.exe --verify build\th095.dat
.\build\th95.exe --extract build\audit-local build\th095.dat
```

`log.txt` 写在当前工作目录；其中记录实际读取的 DAT/BGM 路径及资源、音频错误。

Mission Select 读取主 DAT 同目录的 `scoreth095.dat`，缺失时使用空档内存；通关离开关卡时会按原版 `0x435910` 写回该文件（照片 `bs_*.dat` 仍不写，见 `docs/save-file.md`）。任务评语绘制需要 DirectX 运行库中的 `d3dx9_43.dll`。

正常启动显示原版启动图，呈现一帧后立即开始准备标题资源，同时播放 `nowloading.anm` 的文字/旋转花形。资源就绪后直接进入标题并启动 BGM，加载提示按原脚本淡出。普通启动不运行会额外等待数秒的校准，也不附加测试延迟或等待确认键；提示播放时长取决于实际资源加载时间。


## 操作与功能边界

| 按键 | 当前行为 |
| --- | --- |
| ↑ / W、↓ / S | 选择菜单，支持按住重复 |
| Z / Enter / Space | 确认 |
| X / Esc | 先选中 Quit；已在 Quit 时退出 |
| Help 清单 | ↑/↓ 选择九页条目，支持按住重复与环绕；Z/Enter 进入，X/Esc 返回标题 |
| Help 页面 | ←/→ 翻页（0–8，首尾不环绕），Z/Enter 或 X/Esc 回到清单 |
| Mission Select | ←/→ 切等级，↑/↓ 选任务，均环绕；Shift 隐藏角色与评语，X/Esc 返回标题 |
| Music Room | ↑/↓ 选曲环绕，Z/Enter 切歌，X/Esc 返回标题 |
| Option | ↑/↓ 选七行（不连发），←/→ 调显示模式/BGM/SE 音量，仅「終了」行的 Z 或 X 返回 |

Game Start 进入 Mission Select，已接入原始任务行、说明、角色、评语、等级开放条件和记录数字。Music Room 与 Option 已按原版状态机接入；六个 LV1 场景可运行照片、弹幕、碰撞、退场和结果流程。Replay 已支持 LV1，后续关卡不在当前对齐范围。完整逐帧与音频对照仍待完成。

## 构建与验证

当前已验证 Windows / MinGW-w64 / CMake。静态链接 MinGW 运行库；MSVC 构建未验证。

```powershell
cmake -S . -B build -G "MinGW Makefiles" -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release -j 4
ctest --test-dir build --output-on-failure
python tools\archive_manifest.py build\th095.dat
python tools\archive_manifest.py build\th095c.dat
python tools\replay_manifest.py th95\全通关REPLAY --output build\reference-replay-manifest-structured.csv
python tools\replay_payload.py "th95\全通关REPLAY"
python tools\score_container.py th95\scoreth095.dat
python tools\bestshot_inspect.py th95\bestshot\bs_01_1.dat
.\build\th95.exe --smoke-test build\title-fixed.png build\th095.dat
.\build\th95.exe --startup-test build\startup-no-wait build\th095.dat
.\build\th95.exe --startup-test build\startup-slow build\th095c.dat --slow-loading
.\build\th95.exe --help-test build\help-rewrite-ja build\th095.dat
.\build\th95.exe --help-test build\help-rewrite-cn build\th095c.dat
.\build\th95.exe --mission-test build\mission-final-ja build\th095.dat
.\build\th95.exe --option-test build\option-final-ja build\th095.dat
.\build\th95.exe --option-test build\option-final-cn build\th095c.dat
.\build\th95.exe --mission-test build\mission-font-cn build\th095c.dat
.\build\th95.exe --mission-test build\mission-final-profile-ja build\th095.dat --score build\score-fixture-full.dat
python tools\anm_inspect.py build\audit-fixed\title.anm --scripts 145,146
```

CTest 在配置时发现 `build/th095.dat` / `build/th095c.dat` 才添加相应原始资源测试。资源文件不随源码分发。

`--replay-trace` 通过游戏的关卡加载和回放更新路径输出 JSONL。每行 `tick` 记录零基输入序号、输入字、随机种子、玩家与相机状态，并在对应帧附上快门或碰撞来源。末行 `summary` 记录停止原因和结算。诊断不创建窗口或音频设备，也不写成绩存档。

```powershell
.\build\th95.exe --replay-trace build\replay\th95_01.rpy build\lv1-replay.jsonl build\th095.dat
```

`replay-lv1-1` 使用当前的日版归档与 LV1-1 录像。测试通过 SHA-256 识别样本，连续运行两次并逐字节比较轨迹，同时检查快门、碰撞和结算。样本缺失或内容变化时跳过测试。运行命令为 `ctest --test-dir build -R replay-lv1-1 --output-on-failure`。

该录像的原版和复刻版均在零基 tick 427 / 892 / 1597 拍摄，单张得分分别为 8840 / 10780 / 9820，完整消费 1738 个输入 tick，无碰撞，以 3/3 张、29440 分结算。六个 LV1 社区样本另有独立回归，检查快门、得分、输入消费和结果。

这证明了样本的通关行为，没有证明所有状态或画面完全一致。可用 `--replay-frames <rpy> <dir> [dat]` 走标题回放入口并导出视觉检查点。采样方法、像素差异和待核对项见 [LV1-1 录像逐帧对照](docs/lv1-replay-observation.md)。

本次两个归档均为 **262/262 条解码长度匹配、0 条不足**，已生成各自 CSV 内容哈希清单。长度匹配、当前解码输出哈希和标题画面检查不等同于全部资源已与原版加载器逐字节对比。fixture 测试覆盖解密边界、LZSS 截断/终止/重叠复制、标题页表、六项动画位置/中断和 3600 帧背景执行。

`--smoke-test` 运行约 12 秒，保存两张 PNG，要求截图成功且 BGM 设备播放位置推进后才返回成功。它验证提交到音频设备，不代替实际试听，也没有覆盖约 96 秒后的音乐循环边界。

`--startup-test` 默认不加延迟，保存六个启动/加载/标题画面检查点，并检查启动期间静音、进入标题后 BGM 设备位置推进。只有显式传入 `--slow-loading` 才额外模拟 90 tick 慢速读取。日文默认启动和中文显式慢速检查均已通过；记录与截图位于对应输出目录。原版同帧对照、完整启动配置和失败提示尚待完成，详见启动记录。

## 分析与后续工作

- [符卡宣言蓝色墨迹背景还原依据](docs/spell-banner-backdrop.md)
- [AI/开发者项目交接说明](docs/ai-handoff.md)
- [本次标题修复依据与验证记录](docs/title-recovery.md)
- [启动动画逆向依据与验证记录](docs/startup-animation.md)
- [逆向分析记录](docs/th095-reverse-analysis.md)
- [原版运行基准首轮记录](docs/reference-baseline.md)
- [回放容器与载荷解密参数](docs/replay-format.md)
- [录像链路：录制、保存、浏览、播放](docs/replay-pipeline.md)
- [首页挂机演示（attract / demo 回放）](docs/demo-playback.md)
- [分数文件容器](docs/score-file.md)
- [Help 界面依据与实现](docs/help-screen.md)
- [Mission Select 依据与实现](docs/mission-select.md)
- [Music Room 依据与实现](docs/music-room.md)
- [Option 依据与实现](docs/option-screen.md)
- [bestshot 照片格式证据](docs/bestshot-format.md)
- [面向 Emscripten 的平台/核心边界](docs/port-architecture.md)
- [`th095.cfg` 200 字节配置](docs/th095-cfg.md)
- [移植路线图与任务清单](docs/th095-replication-plan.md)
