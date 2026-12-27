# P2 基准与健壮性（Windows 实测记录）

## 环境与命令

- 机器：Windows 11 10.0.26300，Intel N150（4 逻辑核），11.75 GB RAM，host `DESKTOP-IAQSRK4`。
- 工具链：MSVC 19.50.35724，CMake 4.1.2-msvc8，Ninja 1.12.1；预设 `p2-release`（Release）。
- 命令：`cd five; .\out\p2\bin\five_p2_bench.exe > p2-bench.json`（`five.bench/1` JSON，自描述环境/编译器/预设/git 提交与 dirty 状态；归档见 `_team/reports/five-p2/results/p2-bench.json`）。
- 工作负载：固定根局面（黑 (7,7)、白 (8,8)，黑行）：
  - `sims_200_t1_tactical` / `sims_200_t1_uniform`：200 模拟、threads=1、seed=20261227、7 次重复；
  - `sims_1000_t4_tactical`：1000 模拟、threads=4、5 次重复；
  - `time_200ms_t1_tactical`：200ms 软时间预算、threads=1、5 次重复；
  - `selfplay_fixed_seed_32sims`：固定 seed、每手 32 模拟、threads=1 的整局自对弈（步数/延迟/结果/hash）。

## 实测结果（Release，MSVC）

| 工作负载 | 延迟 p50 / p95 (ms) | 模拟数 | 节点数 | nps (中位) | 备注 |
|---|---|---|---|---|---|
| sims_200_t1_tactical | 482.49 / 504.83 | 200 | 201 | 415 | 默认战术 rollout；固定预算精确 |
| sims_200_t1_uniform | 346.52 / 379.25 | 200 | 201 | 578 | 仅对照（均匀随机 rollout） |
| sims_1000_t4_tactical | 806.79 / 1074.08 | 1000 | 1001 | 1241 | root-parallel 4 线程树合并 |
| time_200ms_t1_tactical | 201.42 / 203.06 | ~78（中位） | ~79 | 388 | 软时间上限，实际略超 <4ms |
| selfplay_fixed_seed_32sims | 每手 p50 104.10ms（整局合计 3678.0ms） | 1248（39 手） | — | — | 结果 black 胜，final_hash `f397ab56c9dc1b87` |

说明：

- 延迟是 `engine->search()` 的墙钟时间；`nps = simulations*1000/elapsed_ms` 与结果统计一致。
- `max_simulations` 为硬上限（`simulations` 精确等于预算；overshoot_bound=0）；`time_limit_ms` 为软上限（每步模拟前检查，单次 rollout 可能略超）。
- tactical 比 uniform 慢约 28%（每步 `winning_moves` 扫描 + 局部密度加权），换取 8/8 固定战术集通过。固定战术集在 `p2.classic_mcts` 与 AI 独立 harness 均通过（8/8，1000–3000 模拟/例，seed=20261227，threads=1），实际运行见 `_team/reports/five-p2/results/`。
- 内存：进程峰值工作集约 **5.7 MB**（工具本身包含 core/search/service；不含旧引擎）。
- 以上为提交 `b98bd4e` 干净工作树（`git_dirty=false`）的最终基准；同机 WIP 首轮数值（tactical p50 436ms/459 nps）受调度噪声影响略低，归档以 `results/p2-bench.json` 为准。

## 与 P0 旧 MCTS 对照（同一机器，归档数据）

P0 归档（`_team/reports/five-p0-baseline/results/bench*.txt`，旧 `five_bench`，旧引擎自动多线程）：

- `rollouts/s` 随场景约 **1717–3628**（timeout=0 约 1717；timeout=1/2/5 约 2182–2866；timeout=30 约 3249；limit=1000 约 2784；另 P1 QA 复测 3853–4183 的规则层随机 playout 数值不可直接对比）。
- 搜索线程 3–4 常驻、峰值 7–9；峰值工作集 6.9–69 MB。
- P0 的 "rollout" 是旧引擎内部迭代，与 P2 的 `simulation`（完整 RuleSet rollout，含战术检测/`Position` 拷贝）定义不同；P0 也不具备本 P2 的可复现/取消/协议统计保证。

结论（如实）：

- **不宣称 P2 比 P0 更快**：P2 ClassicMctsEngine 是单线程可复现的经典 MCTS 基线，tactical 单线程约 415 sims/s（200 模拟 p50 482ms）；uniform 578 sims/s；4 线程约 1241 sims/s。相对 P0 旧多线程 urgency MCTS 的 rollouts/s 数值较低，主要来自稳健的 RuleSet 调用、tactical 扫描、Position 拷贝与单线程默认预算。
- 相对 P1 单线程 random_playout（181–499 局/s）不可直接换算为 MCTS 模拟数；P1 性能回归门禁（`p1-gate.ps1`）仍独立有效。
- P2 验收不以“绝对速度超过 P0”为门禁；门禁是：8/8 战术固定局面（固定 seed/预算）、固定 seed 自对弈可复现（着法/hash/结果逐位一致）、预算/取消/统计契约、协议/schema 契约、legacy 适配器冒烟与 P0/P1 回归。延迟/节点/步数作为**基线归档**，供 P4 PUCT 优化与 QA 设定回归阈值；建议 QA 至少锁定：tactical 8/8、自对弈 digest 相同、200 模拟 p95 不超过例如 3000ms（本机基线路径留 6× 余量，P2 实测 505ms）与 time_limit 软超不超过 2×（实测 ~201ms/200ms）。

## 健壮性：ASAN / TSAN / 线程生命周期

- **ASAN（实际执行，非“未跑声明”）**：使用 VS Build Tools 自带 **clang-cl 20.1.8**，直接以 `/std:c++17 /EHsc /O1 /MD /fsanitize=address` 构建并运行（CMake 的 MSVC-like 链接包装在此工具链下不接受 lld-link 的 `/fsanitize=address`，故用 clang-cl 驱动直接编译链接；运行时需把 `VC\Tools\Llvm\x64\lib\clang\20\lib\windows\clang_rt.asan_dynamic-x86_64.dll` 所在目录加入 PATH）：
  - `tests/service_protocol_test.cpp` + 全部 core/search/service 源：**`service_protocol_test PASS`，exit 0，ASAN 无报告**（覆盖 hello/会话/事件/undo/重开/终局/和棋/模型回退/协议错误等完整流程；含异步搜索线程/取消/接管）。
  - `tests/classic_mcts_test.cpp`（同法构建）：**`classic_mcts_test PASS`，exit 0，ASAN 无报告**（含 8/8 战术集、固定 seed 自对弈 `plies=39 result=black hash=f397ab56c9dc1b87`、线程 1/2/4、取消/deadline、解析/回退与服务内 mock 引擎/模型测试）。日志摘要见 `_team/reports/five-p2/results/asan-summary.txt`。
  - 说明：Release `/MD` 路线可行；Debug `/MDd` 被 clang-cl ASAN 拒绝（AddressSanitizer 不支持 debug runtime），这是 ENV 限制，不是代码失败。
- **TSAN**：Windows 上不可用（工具链没有可用的 ThreadSanitizer 运行时）；**不声称 TSAN 通过**。等价检查：
  - 并发压力测试 `p2.service_concurrency`：两客户端并发搜索并且只取消一个、4 客户端×多轮 session 压力、思考中断开清理、8 轮重开/取消/悔棋循环；均通过。
  - 锁序/生命周期代码审查：统一锁序 连接→会话→任务→worker 容器；worker 完成不持容器锁；命令接管（cancel/undo/new_game/set_options/disconnect）在会话锁内设置 `command_takes_over` + cancel 标志并等待 `engine_done`，natural finalize 再取会话锁时见 `finalized`/`take_over` 直接返回；worker 由 reaper join，`GameService` 析构 join reaper/worker；无 detached；无全局线程池/单例可变状态；`JobContext::cancelled` 为原子读，deadline 只读。
  - 服务/协议核心不依赖 Windows API（除 `ws_server.cpp` 的 Winsock 实现），Linux 可构建核心；但本机 Linux 环境不可用，**未在 Linux 实测**（ENV 风险）。
- **WS 传输**：仅 Windows 实现；本机 127.0.0.1、无 TLS/鉴权/Origin 校验；`p2.ws_e2e` 用真实 TCP/WS 握手 + 掩码文本帧（含 126/127 扩展长度）+ 两客户端 + 活跃搜索期间另一客户端可用 + 错误帧后继续可用。
- **失败路径**：illegal_move/version_conflict/not_your_turn/game_over/search_in_progress/unsupported/out_of_range/unknown_* 等均测试；worker 线程异常转为 `internal`；进度回调抛异常不会破坏搜索；`search()` 返回后不再回调进度。

## 已知未覆盖 / 环境限制（如实）

- Linux 构建/运行、真 TSAN、真实多进程高并发长时间 soak 未执行（Windows 单机测试与 ASAN/并发压力为证据）。
- 真实 NN 模型/ONNX 推理未接入（P2 仅模型注册/可用性/回退路径与 `uniform-v1` evaluator 对照）；`analyze` 仅 capability 预留（返回 unsupported）；禁手规则插件不在 P2。
- P0 旧引擎数值归档自同一机器但不同时间，机器噪声/线程调度不同；对照仅作基线，不作严格倍数验收。
