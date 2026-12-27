# five P0 基线：构建 / headless 驱动 / 基准 / 旧行为对照

> 日期：2026-12-27（Asia/Shanghai）
> 阶段：P0 · 现状冻结与基线（第一验收里程碑 P0–P2 的 Stage 1）
> 原则：**只冻结与度量，不改行为**。`src/`、`include/`、`flat_white*/`、`build/` 下的旧代码与旧构建文件全部未改动；本次只新增构建入口、脚本、headless 工具、测试与本文档。
> 目标口径以 `D:\Develop\github\_team\reports\five-architecture-and-tech-plan.md` v1.1 的「决策记录（2026-12-27，已拍板）」4/6/8 为准；本文记录的是**旧行为**，仅作 P1 对照，不是目标行为。

## 1. 基线身份

| 项目 | 值 |
|---|---|
| 仓库 | `D:\Develop\github\Monte-Carlo\five` |
| 基线提交（base HEAD，未修改） | `35afccdd6bc201fd3f398361c2f23b452a9fb752`（short `35afccd`） |
| 与设计文档记载的 `35afccd` | **一致**（实测 `git rev-parse HEAD` = `35afccdd6bc201fd3f398361c2f23b452a9fb752`） |
| 基线提交日期 | 2020-05-03 01:05:01 +0800（`update`） |
| 本地分支 | `chore/p0-baseline`（从 `master` 切出；本地提交，未 push、未改 remote、未重写历史） |
| 本地基线标签 | `p0-baseline-35afccd`（annotated，指向 `35afccd`，仅本地） |
| P0 交付头（验收版本） | `41bc6ac60ea7fd14028bf4e07828572f7391a65e`（short `41bc6ac`，P0 第 6 个提交）；本地标签 `p0-delivered-41bc6ac`（annotated，仅本地）。`35afccd` 是未改代码的基线，两者不要混淆。 |
| 工作区说明 | `docs/architecture/` 是此前 W9/W10 的架构页面，进入 P0 前即已存在且未跟踪；**未纳入本次 P0 提交**。P0 新增文件只在 `CMakeLists.txt`、`CMakePresets.json`、`.gitignore`、`scripts/`、`tools/`、`tests/`、`docs/p0-baseline/`。 |

### 1.1 环境（实测）

| 项目 | 值 |
|---|---|
| OS | Microsoft Windows 11 Home，NT `10.0.26300.0` |
| CPU | Intel(R) N150，4 物理核 / 4 逻辑处理器（`hardware_concurrency = 4`） |
| 内存 | 11.75 GB |
| GPU | Intel(R) Graphics（集成显卡，无 NVIDIA GPU；P0 未使用） |
| 编译器 | MSVC `19.50.35724`（x64，`_MSC_VER = 1950`，VS Build Tools 18 / `C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools`） |
| CMake | `4.1.2-msvc8`（VS Build Tools 自带） |
| Ninja | `1.12.1`（VS Build Tools 自带） |
| Windows SDK | `10.0.26100.0` |
| Shell | Windows PowerShell `5.1.26100.10248`（脚本也应为 PowerShell 7 兼容） |
| 旧 Qt5 / VS2017 (v141) | 本机无 Qt5；旧 GDI 工程依赖 VS2017 `v141` + SDK `10.0.17134.0` + 预编译 `five.lib`。**旧 UI 不复活、不构建**（按任务单与决策记录 8）。核心库不依赖 Qt/Win32，仅 C++17 STL。 |
| 测试时机器状态 | 与其他 Bot 的预研任务共享 4 核机器，基准期间有并行负载；rollouts/s 波动较大（实测约 1.2k–4.0k/s），详见 §4.4。 |

## 2. 一键构建

### 2.1 入口

新增仓库根 `CMakeLists.txt` + `CMakePresets.json` 作为 P0（及后续）唯一的新构建入口；**旧的 `build/CMakeLists.txt` / `.pro` / `.vcxproj` 保持原样**（`build/CMakeLists.txt` 仍会 `add_subdirectory(flat_white)` 并依赖 Qt5 Quick，因此不要用旧 `build/` 目录做 P0 构建）。

```powershell
cd D:\Develop\github\Monte-Carlo\five

# 只构建（配置 out/p0 + Ninja Release）
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\build.ps1

# 构建并运行 CTest（headless smoke + 旧行为对照）
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\build.ps1 -Test
```

`scripts/build.ps1` 的行为：用 `vswhere` 找 VS Build Tools → `Launch-VsDevShell.ps1` 导入 x64 MSVC 环境（失败则用 `vcvars64.bat` 捕获环境作为 fallback）→ `cmake --preset p0-release` → `cmake --build --preset p0-release` →（`-Test`）`ctest --test-dir out/p0 --output-on-failure`。（脚本命名为 `build.ps1` 而非 `build-core.ps1`：父仓库 QtCreator `.gitignore` 第 30 行忽略 `*build-*`。）

可选预设：`p0-release`（`out/p0`）、`p0-debug`（`out/p0-debug`，`-Preset p0-debug`）。也可手工在 VS 开发者环境里 `cmake --preset p0-release && cmake --build --preset p0-release && ctest --preset p0-release`。

### 2.2 目标与产物（`out/p0/bin/`）

| 目标 | 产物 | 说明 |
|---|---|---|
| `five` | `five.dll` + `five.lib` | 旧核心共享库，源文件仍是 `src/five.cpp`（行为未改）；导出 `include/five.h` 的 3 个 C API |
| `five_headless` | `five_headless.exe` | headless 驱动 / 冒烟 CLI（只用公开 C API） |
| `five_bench` | `five_bench.exe` | 基准工具（rollouts/s、思考时间、内存、线程、CPU） |
| `five_old_behavior_test` | `five_old_behavior_test.exe` | 旧行为对照用例（直接包含 `src/five.cpp` 以检查 `simulation()`、`steps` 等内部路径，不链共享库） |

构建告警：仅旧代码 `src/async.h(47)` 的 `warning C4858`（`std::lock_guard { lock_ };` 临时量），P0 按要求不改旧代码。`out/` 已在 `.gitignore` 中。

## 3. Headless 驱动与冒烟

### 3.1 CLI

```powershell
out\p0\bin\five_headless.exe --help
out\p0\bin\five_headless.exe smoke --timeout 0 --moves 2
out\p0\bin\five_headless.exe move --x 7 --y 7 --timeout 0
```

- `smoke`：新建对局 → **AI 首手**（输入坐标无效）→ 若干组 **玩家落子 + AI 回应**（默认 2 组）→ **重启**（`five_start_game`）→ 重启后的 AI 首手 → 正常**退出**。每步断言：至少 1 次**回调**、回调 payload 合法（坐标 0..14、visits/win 非负、rate∈[0,1]、score 非 NaN）、`five_calc_next` 返回正 visits、结果坐标合法、AI 不返回玩家刚下的位置/已占位置、空盘首手为 `(7,7)`；任一失败以非 0 退出并打印 `SMOKE FAIL`。
- `move`：在全新对局上执行一次 `five_calc_next`（不带 `--x/--y` 即 AI 首手），打印一行文本结果 + 一行 JSON。
- 默认 `timeout=0`（旧语义 = 1 次 ~1s 循环 + 1 次回调），`limit=unlimited`。CLI 的 `--timeout` / `--limit` 显式传给 `five_prepare`。冒烟全程约 4 秒。

### 3.2 实测冒烟输出（归档：`results/smoke.txt`）

```
== five_headless smoke: moves=2 limit=unlimited timeout=0 ==
ai-first wall_ms=1017 visits=3933 result=(7,7) callbacks=1 last_total=3932 max_total=3932 children=1 cb_first_ms=1016 cb_last_ms=1016
player+ai wall_ms=1020 visits=118 result=(5,9) callbacks=1 last_total=3756 max_total=3756 children=98 cb_first_ms=1010 cb_last_ms=1010
player+ai wall_ms=1015 visits=136 result=(4,11) callbacks=1 last_total=3734 max_total=3734 children=116 cb_first_ms=1007 cb_last_ms=1007
after-restart wall_ms=1016 visits=4408 result=(7,7) callbacks=1 last_total=4385 max_total=4385 children=1 cb_first_ms=1010 cb_last_ms=1010
SMOKE PASS
```

（玩家依次在 `(0,0)`、`(1,0)` 落子；AI 回应与 rollout 数因旧引擎随机性每次不同，但 `(7,7)` 首手、有效坐标与退出码稳定。）

## 4. 基线基准

### 4.1 方法

工具：`out\p0\bin\five_bench.exe`（源码 `tools/five_bench.cpp`）。固定局面 `center` = 玩家黑棋在 `(7,7)`（`five_calc_next(&7,&7)`），旧 MCTS 为黑方回应；`empty` 为 AI 空盘首手（可用 `--position empty`）。

每次 `five_calc_next` 记录：

- **思考时间** = `five_calc_next` 墙钟耗时（包含旧实现每次至少 1 秒的 sleep/回调周期与 join 等待）；
- **rollouts** = 最后一次回调的 `t`（`total__`）；**rollouts/s** = `rollouts / wall_ms × 1000`（平均吞吐，含每秒检查点空转）；`returned_visits` 是 `five_calc_next` 返回的最佳子节点 visits（与总 rollouts 不同，两者都记录在 CSV/JSON）；
- **内存** = `GetProcessMemoryInfo` 每 50 ms 采样的 Working Set / PrivateUsage 峰值（以及进程生命周期峰值）；
- **线程** = Toolhelp32 快照每 50 ms 采样的进程线程数峰值（`threads_peak_search` = 原始峰值 − 1 个基准采样线程；另记录调用前/调用后）；**CPU%** = 进程 user+kernel 时间增量 / 墙钟 × 100（4 核上限 400%）。

预算语义（旧代码，未改）：

- `timeout=N` → `do_calc` 循环 `N+1` 次（每次 `sleep_for(1s)`），共约 `N+1` 秒、`N+1` 次回调；UI 旧设置为 `timeout=30`（初始值也是 30）。
- `limit=N` → rollout **软上限**，每个 ~1 秒循环结束时才检查；第一次检查前通常已远超 N。
- 旧 C API 没有线程数参数；`async::works()` 固定创建 `std::thread::hardware_concurrency()` 个工作线程（本机 4 个）。

### 4.2 主基准表（同进程连续跑、1 秒 warmup、3 次重复；归档于 `results/bench.{txt,json,csv}`）

生成时间（UTC）：`2026-12-27T09:16:16Z`。`wall`/`rollouts` 为 3 次中位数，`rps` 后为 [min..max]；`--include-31s` 的 31 秒场景只跑 1 次。

| 场景 | 预算 | 重复 | 思考时间(ms) | rollouts(中位) | rollouts/s 中位 [min..max] | 回调数 | CPU%中位 | WS 峰值(KB) | Private 峰值(KB) |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| `time-timeout0` | timeout=0（≈1s） | 3 | 1030 | 3625 | 3519.4 [3078.3..3595.2] | 1 | 346 | 11716 | 7620 |
| `time-timeout1` | timeout=1（≈2s） | 3 | 2029 | 7362 | 3628.4 [3568.2..3807.0] | 2 | 320 | 14744 | 10992 |
| `time-timeout2` | timeout=2（≈3s） | 3 | 3060 | 9587 | 3142.3 [2476.6..3415.4] | 3 | 270 | 16528 | 12888 |
| `time-timeout5` | timeout=5（≈6s） | 3 | 6100 | 20842 | 3416.2 [3239.8..3791.3] | 6 | 291 | 26816 | 23404 |
| `time-timeout30-legacy-ui` | timeout=30（≈31s，旧 UI 设置） | 1 | 31443 | 109908 | 3495.5 | 31 | 297 | 75592 | 74344 |
| `limit-1000` | limit=1000（软上限） | 3 | 1016 | 3258 | 3206.7 [2611.0..3843.3] | 1 | 275 | 76952 | 75780 |
| `limit-10000` | limit=10000 | 3 | 5078 | 12105 | 2535.5 [2156.3..3981.9] | 5 | 199 | 86280 | 85440 |
| `limit-50000` | limit=50000 | 3 | 15190 | 52421 | 3378.7 [3040.8..3694.1] | 15 | 280 | 91412 | 91144 |

读表要点：

- 31 秒场景实测 `callbacks=31`、`wall≈31.4s`、rollouts≈110k、rps≈3.5k，印证「timeout=30 → 31 个循环」；`time-timeoutN` 均为回调 N+1 次、耗时 ≈ (N+1)s。
- `limit=1000` 在第一次检查前已完成 2671–3874 rollouts（软上限被大幅超过）；`limit=10000` 实际 11023–12875；`limit=50000` 实际 51322–52474。**rollouts 总是 ≥ limit，且停止时刻落在 1 秒检查点上**。
- **内存按进程累计**：主基准所有场景在同一进程里连续跑，旧引擎的节点池/堆不会归还 OS，因此 `limit-*` 行的 WS/Private 已包含前面 31 秒场景的高水位（~74MB 起）。**按预算隔离的内存请看 §4.3 独立进程数据**。
- **线程**：主基准早期行 `threads_before/peak_search/after` 为 `8/9/8`，从 `time-timeout5 #3` 起变为 `5/6/5`。引擎本身的稳定结构 = 主线程 1 + `async` 线程池 4（= `hardware_concurrency`，首次搜索时创建）+ 搜索期间 `job__` 线程 1、调用结束后 join = **稳态 5 → 搜索峰值 6**（均不含基准采样线程）。早期多出的 3 个线程是进程启动/运行库相关的瞬时线程，随后退出；不是 `five.cpp` 创建的。CPU%持续 >100%（约 270–350%）说明 `async` 池在单步扩展里并行跑 rollout。
- `rollouts/s` 受共享机器负载与引擎随机性影响，三次重复的 min..max 可相差 21%–45%（如 `time-timeout2` 2477–3415/s）；不要把单次值当硬阈值。

复现命令：

```powershell
# 快速（约 100 秒）
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\run-bench.ps1 -Repeats 3

# 完整（含 31 秒旧 UI 预算场景，约 2.5 分钟）
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\run-bench.ps1 -Repeats 3 -Include31s `
    -JsonPath out\p0\results\bench.json -CsvPath out\p0\results\bench.csv
```

### 4.3 按预算隔离的内存/线程数据（每个预算一个新进程、无 warmup、1 次；归档于 `results/bench-isolated*.csv`）

命令：`powershell -NoProfile -ExecutionPolicy Bypass -File scripts\run-bench-isolated.ps1 -ResultsDir out\p0\results-isolated`

同一天连续跑了两次（run A / run B）以观察波动；内存两次一致，rollouts/s 受机器共享负载影响。下表 run A 为主、括号为 run B；

| 预算 | 思考时间(ms) | rollouts | rollouts/s | WS 峰值(KB) | Private 峰值(KB) | 线程 before/peak_search/after |
|---|---:|---:|---:|---:|---:|---|
| timeout=0（≈1s） | 1020 (1004) | 2760 (1724) | 2705.9 (1717.1) | 7760 (6972) | 3456 (2728) | 4/9/8 (3/8/7) |
| timeout=1（≈2s） | 2064 (2034) | 3247 (5009) | 1573.2 (2462.6) | 8096 (9568) | 3868 (5372) | 4/9/8 (4/9/8) |
| timeout=2（≈3s） | 3052 (3038) | 7096 (8707) | 2325.0 (2866.0) | 11012 (12144) | 6788 (7952) | 3/8/7 (4/9/8) |
| timeout=5（≈6s） | 6054 (6100) | 18310 (13308) | 3024.5 (2181.6) | 18716 (15316) | 14728 (11276) | 4/9/8 (4/9/8) |
| timeout=30（≈31s，旧 UI） | 31404 (31364) | 99959 (101903) | 3183.0 (3249.0) | 67600 (68984) | 65560 (67004) | 4/9/7 (3/8/7) |
| limit=1000（软上限） | 1024 (1017) | 3693 (2831) | 3606.5 (2783.7) | 8464 (7732) | 4216 (3400) | 4/9/8 (4/9/8) |
| limit=10000 | 5080 (4052) | 11999 (12355) | 2362.0 (3049.1) | 14300 (14488) | 10236 (10376) | 4/9/8 (4/9/8) |
| limit=50000 | 14209 (17185) | 50873 (51038) | 3580.3 (2969.9) | 38708 (38760) | 35520 (35468) | 4/9/8 (4/9/8) |

读表要点：

- 冷启动第一次搜索时，线程从 before≈3–4 变为搜索峰值 8–9（不含采样线程）= 新建 `async` 池 4 个工作线程 + `job__` 1 个；调用后 7–8（池保留、`job__` 已 join）。
- 内存随搜索树增长明显：≈1s 7–8MB WS；≈6s 15–19MB；≈31s 67–69MB；limit=50000 约 38MB。**当前旧引擎长时间思考的内存代价高，且无置换表/无上限**——这是 P0 记录的性能事实，供 P1/P2 优化对照。
- `timeout=1` 的冷启动一次只跑 3247/5009 rollouts，明显低于线性外推（1s 场景 ~2–3k + 第 2 秒），与该轮共享机器调度/随机搜索树有关；重复完整基准可复现量级而非精确值。

### 4.4 噪声与口径说明

- 基准运行期间本机同时有其他 Bot 的预研任务；4 个逻辑核被共享，CPU%在 107%–366% 间变化，rollouts/s 最低约 1.2k、最高约 4.0k。主表用 3 次重复中位数，CSV/JSON 保留全部原始样本（`out/p0/results/bench.json` 的 `runs` 数组；归档同结构）。归档主基准之后、同日另跑过一轮不含 31 秒/隔离场景的 `p0-gate.ps1`（验证脚本链）：`limit-1000` 3 次仅 1190–2093 rollouts/s（机器更忙），且因未先跑 31 秒场景，进程 WS 仅约 24MB；这再次说明 **rps 受共享负载影响、内存按进程累计**，对比时须同机同时段并看多次重复分布，不能拿单次值直接当回归依据。
- 旧引擎不可设 seed：RNG 为每线程 `std::default_random_engine(std::random_device{}())`，`get_best()` 平票依赖 `unordered_map` 迭代顺序；同预算重复间结果/rollouts 不同是预期行为。P0 不做确定性断言，也不设性能门禁阈值；阈值方法由 QA 在门禁草案中定义（建议后续用多次重复的中位数 + 相对 P0 的比例范围）。
- 「思考时间」包含旧实现每秒检查点之间的 sleep 等待与 join 尾部，所以 1 秒预算下平均 rollouts/s 会低于纯并行 rollout 峰值；这是旧 API 的**观测语义**，不是纯算法吞吐。
- 内存/线程为 50ms 采样，可能漏掉更短的尖峰；`ws_process_peak_kb` 为进程生命周期高水位（累计），解释同 §4.2。主基准的每行 JSON/CSV 同时包含 `ws_peak_kb`、`private_peak_kb`、`ws_process_peak_kb`。
- 非 Windows 未验证；`five_bench` 在非 Windows 下内存/线程/CPU 采样返回 0（仅 C++ 核心构建目标保持跨平台）。

## 5. 旧行为对照用例（P0 固定证据）

工具：`out\p0\bin\five_old_behavior_test.exe`（源码 `tests/old_behavior_test.cpp`，直接包含 `src/five.cpp` 以访问 `simulation()` 与 `steps`；不改库代码）。默认快速模式 39 项检查、约 6 秒；`--slow` 追加默认 timeout=30 的 31 秒实测，共 **43 项检查**。

归档输出（`results/old-behavior.txt`，`--slow`）：**`RESULT: PASS (43 checks, 0 failures)`**。对应目标口径见决策记录 4（恰好连五胜、满盘和棋、无禁手）、6/8（深度/时间语义、旧 bug 不保留）。

### 5.1 `over()` / `set_and_check()` 胜负形态

由 `board::set()` 交替摆好前置棋子后，用与搜索相同的 `board::set_and_check(c)` 补上最后一手（黑/白由前置子数决定）：

| 用例 | 形态（行 7） | 最后一手 | 旧结果（实测） | 目标口径（决策记录 4） |
|---|---|---|---|---|
| exact-five-black | `xxxxx`（1..4 已有，补 5） | Black (5,7) | **WIN** | 恰好五连胜 → 保留 |
| exact-five-white | `xxxxx` | White (5,7) | **WIN** | 保留 |
| open-four-black | `_xxxx_` | Black (8,7) | **WIN**（旧 bug：活四判胜） | **不判胜**（只有恰好连五） |
| open-four-white | `_xxxx_` | White (8,7) | **WIN**（旧 bug） | **不判胜** |
| blocked-four-black | `Wxxxx_` | Black (8,7) | **no** | 不判胜（保留） |
| overline-six-black | `xxxxxx` | Black (8,7) | **WIN**（`get_match` 截到 4 即返回） | 自由规则恰好连五 → 不判胜（长连禁手由后续规则插件处理） |
| three-in-row-black | `_xxx_` | Black (7,7) | **no** | 不判胜（保留） |

### 5.2 满盘无和棋

构造 15×15 满盘无五连局面：`color(x,y) = ((x + 2y) mod 4) < 2` 给 113 黑 / 112 白，四个方向最长同色连段均为 2（无 `over()`）。预置 224 子（112 黑 + 112 白，交替合法，黑方走最后一手 `(0,0)`），调用 `simulation(b, {0,0})`：

| 事实 | 实测 | 目标口径 |
|---|---|---|
| 最后一手后 `board.full()` | `true` | — |
| `simulation()` 返回值 | `false`（无平局值；满盘无五连时被当作当前行棋方**负**） | 满盘和棋（P1 修正） |

### 5.3 timeout / limit / 回调 / 边界

归档（`results/old-behavior.txt`）实测：

| 用例 | 实测结果 | 说明 |
|---|---|---|
| 初始默认 timeout（`timeout__` 初值 30，`five_prepare(cb, -1, -1)`） | `callbacks=31`，`wall=31248ms`，回调时刻 `[1011, 2015, …, 31243]`，rollouts=122624，结果 `(7,7)` | 旧 UI 传 30；**约 31 次循环/31 秒**，最后一次回调已发生 |
| `timeout=0` | `callbacks=1`，`wall=1017ms`（回调 1096ms），rollouts=4912 | 仍然先睡 1 秒并回调一次 |
| `timeout = size_t(-1)`（默认参数） | 紧接 `timeout=0` 后调用：`callbacks=1`，`wall=1015ms` | **sticky**：`-1` 不会恢复 30，保留上一次值 |
| `timeout=2` | `callbacks=3`（at_ms `[1016, 2025, 3033]`），`wall=3038ms` | N+1 循环 |
| `limit=1, timeout=100` | `callbacks=1`，`wall=1013ms`，rollouts=4849（overshoot 4848） | limit 是**每秒检查一次的软上限** |
| `five_calc_next(nullptr, nullptr)` / `(&x, nullptr)` | 返回 0，不崩溃 | 空指针保护 |
| 空盘 AI 首手 | 每次均为 `(7,7)` | 初始 urgency 只有 `(7,7)` |
| `steps::set` 重复写同一格 | 第二次仍成功，`set_count_` 变 2，值被覆盖 | 旧 bug（P1 修占用检查） |
| `board::set` 重复落同一格 | 第一次黑、第二次被覆盖成白（`get == White`），计数 2，轮次翻两次回 Black | 旧 bug（P1 修） |
| 回调 payload | 所有回调中 child 坐标在 0..14、visits/win 非负、rate∈[0,1]、score 非 NaN、total 单调不降、无 `children>0 && list==nullptr` | 作为旧 API 观测契约 |

复现：

```powershell
out\p0\bin\five_old_behavior_test.exe            # 快速，39 checks，~6s
out\p0\bin\five_old_behavior_test.exe --slow     # 43 checks，~37s（含 31s 场景）
```

> 注意：`five_old_behavior_test` 的断言语义是**钉住旧行为**；P1 修正规则/占用/和棋/时间语义后，其中对应的期望值必须随任务单有意更新（并换成目标规则测试），不要让本测试成为“保留 bug”的回归门。

## 6. 已知问题与边界（未在 P0 修改）

1. **旧引擎线程/全局状态问题仍在**（设计文档 A.1/A.2）：全局单例、`bool volatile run__`、`job__`、`std::atomic` 树节点、`async::works()` 进程级线程池；旧 UI 的 detached 线程问题未触碰。headless 冒烟是**串行**调用（每次 `five_calc_next` 阻塞到结束才下一步），没有也无法在“思考中”从另一线程调 `five_start_game`/再次 `five_calc_next`；该重入/取消竞态属已知高危问题，留待 P2 服务层重做。P0 不把并发取消列为已验证能力。
2. **旧行为缺陷清单**（只记录，见 §5）：活四判胜、长连算胜、满盘无和棋、`steps::set` 覆盖占用、无胜负状态 API、timeout 粘滞、limit 软上限、无 seed、无深度/节点数/nps 上报。目标口径见决策记录 4/6/8，P1/P2 修复。
3. **Qt/GDI 未构建、未复活**：旧 `build/CMakeLists.txt` 仍依赖 Qt5 Quick；旧 GDI `.vcxproj` 仍依赖 VS2017 v141 工具集与预编译库。P0 新入口是根 `CMakeLists.txt`；旧构建文件保持不动。
4. **旧构建脚本的两个 CMake/qmake 入口仍在**（`build/CMakeLists.txt`、`build/*.pro`）；P1 起以根 CMake 为唯一入口，旧文件可后续清理。
5. **构建脚本依赖 Windows + VS Build Tools**（含 C++ 工作负载）；本机 CMake/Ninja 由 Build Tools 自带，脚本已自动导入开发环境。Linux/CI 上可直接 `cmake -S . -B out/p0 -DCMAKE_BUILD_TYPE=Release && cmake --build out/p0 && ctest --test-dir out/p0`（未在 P0 实测）。
6. **基准无 seed、无门禁阈值**：见 §4.4；基线数据只作对照，不构成性能验收线。
7. **共享机器噪声**：参与基准期间有其他 Bot 工作负载；归档重复样本与两次独立进程数据，QA 复跑时建议在机器相对空闲时进行并记录同机对比。
8. `docs/architecture/` 仍未跟踪（历史 W9/W10 交付），不属于本次 P0 改动；避免在工作区清理时误删。
9. 编译告警 C4858 来自旧 `src/async.h`，未修（不改旧行为/不顺手重构）。

## 7. 交付物与归档清单

新增/修改文件（均为新增；未改 `src/`、`include/`、`flat_white*/`、`build/`）：

| 路径 | 内容 |
|---|---|
| `CMakeLists.txt`（根，新增） | P0 构建入口：`five` 共享库 + P0 工具 + CTest |
| `CMakePresets.json`（新增） | `p0-release` / `p0-debug` 配置、构建、测试预设 |
| `.gitignore`（新增） | 忽略 `/out/`、`/build/bin/`、`CMakeUserPresets.json` |
| `scripts/build.ps1` | 一键构建（自动定位 VS 工具链）+ 可选 `-Test` |
| `scripts/run-bench.ps1` | 基准运行封装（JSON/CSV 输出到指定路径） |
| `scripts/run-bench-isolated.ps1` | 每个预算独立进程的隔离内存/线程基准 |
| `scripts/p0-gate.ps1` | 一键门禁：构建 + ctest + 冒烟 + 对照测试 + 基准（`-Include31s`、`-IncludeIsolated`） |
| `tools/five_headless.cpp` | headless 驱动/冒烟 CLI |
| `tools/five_bench.cpp` | 基准工具 |
| `tests/old_behavior_test.cpp` | 旧行为对照用例 |
| `docs/p0-baseline/README.md` | 本说明 |
| `docs/p0-baseline/results/*` | 本次实测原始归档：`bench.{json,csv,txt}`、`bench-isolated*.{csv,txt}`、`smoke.txt`、`old-behavior.txt`、`ctest.txt` |

本次归档结果的 SHA256（生成于 2026-12-27；复跑会产生不同随机数值；`.txt` 日志已统一转为 UTF-8 无 BOM，方便 diff/跨工具读取）：

```
bench.json  F56906FEBE54397DA5FCC7C9C4C6BC062F4F2CC3F2405CC7B157A1FB7E6E2D8E
bench.csv   C677F73128955BD35C234CA00E21944268F54EC65D372E546D12B3DAF233C777
smoke.txt   236E01D15E4D1871B567EEF7CEAC10317F2563EE81A684FB0244B719EC5420A5
```

（`bench-isolated*.csv/txt` 为两次独立进程运行；完整 CSV/JSON 含全部单次样本。）

## 8. QA 独立复核步骤

```powershell
cd D:\Develop\github\Monte-Carlo\five
git rev-parse HEAD             # 基线 commit 35afccdd6bc201fd3f398361c2f23b452a9fb752
git branch --show-current      # chore/p0-baseline
git tag -n                    # p0-baseline-35afccd

# 1) 一键：配置 + 构建 + CTest（headless smoke 4s + old behavior 6s）
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\build.ps1 -Test

# 2) 单独的 headless 冒烟与旧行为（--slow 含 31s 场景）
out\p0\bin\five_headless.exe smoke --timeout 0 --moves 2
out\p0\bin\five_old_behavior_test.exe --slow

# 3) 基准复跑（结果写到新路径，避免覆盖）
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\run-bench.ps1 -Repeats 3 -Include31s `
    -JsonPath out\qa\bench.json -CsvPath out\qa\bench.csv
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\run-bench-isolated.ps1 -ResultsDir out\qa\isolated

# 或者一条命令跑完上述全部（-Include31s -IncludeIsolated 约 3.5 分钟）：
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\p0-gate.ps1 -Include31s -IncludeIsolated -Repeats 3
```

预期：`ctest` 2/2 通过；`five_headless smoke` 输出 `SMOKE PASS` 且退出码 0；`five_old_behavior_test --slow` 输出 `RESULT: PASS (43 checks, 0 failures)` 且退出码 0；基准指标量级与本文件 §4 一致（rollouts/s 因机器负载与随机性会有 ± 数十% 浮动，内存/线程结构一致）。

## 9. 下一步（交接 P1/P2）

- P1：新规则层按决策记录 4 实现（恰好连五、满盘和棋、无禁手），修复 `steps::set` 占用检查；用本文件 §5 的对照用例标明“旧→新”变化，并保留为历史对照或替换为目标规则 Golden。
- P2：`SearchConfig`/`SearchResult` 落实硬预算（时间/模拟数/最大深度上限/线程数）与真实超时、取消、耗时/模拟数/节点数/nps 上报；替换全局单例与 `volatile` 竞态；旧 `five.h` 保留为 legacy 适配层。
- 本 P0 的基准工具与结果只覆盖旧引擎；新引擎需在同一硬件上按同样预算口径重新采样并与本基线对比。
