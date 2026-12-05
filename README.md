# th95 — 东方文花帖（TH095）移植

C++17 / Win32 / Direct3D 9 的原生重实现

## 游戏数据

源码不含资源，需要自备原版安装文件：

| 文件 | 用途 |
| --- | --- |
| `th095.dat` | 日版主归档 |
| `th095c.dat` | 中文版主归档，用 `--dat` 指定 |
| `thbgm.dat` | BGM，需与主归档同目录 |
| `scoreth095.dat` | 成绩存档，缺失时用内存空档 |

## 构建

已验证 MinGW-w64 + CMake ≥ 3.20；MSVC 未验证。依赖系统的 D3D9 / DirectSound / GDI+。

```powershell
cmake -S . -B build -G "MinGW Makefiles" -DCMAKE_BUILD_TYPE=Release
cmake --build build -j 4
```

产物为 `build/th95.exe`（静态链接 MinGW 运行库）。把 exe 放到 `th095.dat` 同目录即可直接启动；DAT 先找 exe 目录，再找工作目录。日志写到当前工作目录的 `log.txt`。

## 命令行

| 参数 | 说明 |
| --- | --- |
| 无参数 | 启动游戏窗口 |
| `--dat <file>` | 指定主归档（默认 `th095.dat`） |
| `--list` / `--verify` | 列出归档条目 / 校验解码长度 |
| `--extract <dir>` | 导出归档 |
| `--replay-trace <rpy> <jsonl>` | 无窗口跑回放，逐 tick 输出状态 |
| `--replay-frames <rpy> <dir>` | 回放并在检查点截图 |
| `--smoke-test <png>` | 标题画面截图 + BGM 设备检查 |
| `--level-test <dir>` | 跑六个 LV1 场景并截图 |

`--help-test`、`--mission-test`、`--music-test`、`--option-test`、`--audio-test`、`--frame-test`、`--startup-test`、`--replay-roundtrip-test` 见 `th95.exe` 无参数时的 usage。

## 浏览器版

需要 Python 3、Bun，以及 Emscripten（仓库内脚本会下载固定版本 6.0.9）：

```powershell
python tools\download-emscripten.py
bun run build:web
bun run serve:web      # http://127.0.0.1:8135
```

打开页面后选择本地的 `th095.dat` 即可运行。产物为 `web/artifacts/th95-archive.js` / `.wasm`。

## 测试

```powershell
ctest --test-dir build --output-on-failure
```

原始资源相关的用例只在 `build/th095.dat` 存在时生成，录像与基准用例还要求对应样本存在，否则自动跳过。`tools/` 下是归档、ANM、ECL、录像、成绩容器的离线检查脚本。