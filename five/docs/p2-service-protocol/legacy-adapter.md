# Legacy C API 适配器（P2）

`include/five.h` 的 3 个入口在 P2 预设下由 `src/legacy/five_adapter.cpp` 实现（`five` SHARED 目标）；旧引擎 `src/five.cpp` 仅编为静态库 `five_legacy_old`，供 P0 对照工具 `five_headless`/`five_bench` 链接（P2 预设下），不进入新服务路径。旧 Qt/GDI UI 不构建、不复活。

## 映射

| legacy 参数/调用 | P2 适配器行为 |
|---|---|
| `five_prepare(call, limit, timeout, p)` | 保存回调/用户指针/limit/timeout（`timeout==size_t(-1)` 保持 sticky 旧值，初值 30 秒）；初始化 freestyle-gomoku 规则与空棋盘 |
| `five_start_game()` | 重置为规则层 `initial_position()` |
| `five_calc_next(px,py)` | 若 `(px,py)` 为合法空点，先按规则层 `is_legal/apply` 落人类子（`(15,15)`/已占/越界视为无输入，旧 API 约定）；若终局返回 0；否则用 `ClassicMctsEngine`（`classic-mcts`、`threads=1`、`rollout_policy=tactical`）搜索，`*px/*py` 输出 AI 最佳着法并落子，返回最佳根子 visits（无候选时 1）；调用一次用户回调（`call(p, simulations, st_info*, n)`，候选映射 `rate_=(q+1)/2∈[0,1]`、`win_≈rate*visits`、`score_`、`visits_`） |
| `limit`（有限 N） | `SearchConfig.max_simulations=max(1,N)`（硬预算；旧语义是软上限） |
| `limit == size_t(-1)` | 不设模拟预算（仍受 timeout 时间预算） |
| `timeout`（有限秒 N） | `time_limit_ms=min(60000,(N+1)*1000)`（N=0 → 1000ms，对应旧“约 1 秒一轮”量级） |
| `timeout == size_t(-1)` | 保持上一次 sticky 值（初值 30 → 31000ms） |
| `call == nullptr` | 不回调 |

规则只来自 `RuleRegistry::builtin()` 的 freestyle-gomoku RuleSet；搜索只来自注册的 `ClassicMctsEngine`；不复制规则、不包含旧 MCTS。

## 与 P0 旧行为的差异（有意，不作为目标行为）

- 旧引擎首手固定中心 (7,7)；适配器首手由引擎决定，不保证中心。
- 旧 `limit` 在每秒轮询处软检查；适配器为模拟硬上限。
- 旧 `timeout=N` 为 N+1 次 ~1s 回调循环；适配器为时间预算，且只在结束时回调一次（无每秒进度循环，UI 不复活）。
- 旧引擎活四判胜、满盘无和棋等 P0 行为不继承；目标行为以 freestyle-gomoku v1 规则层为准（恰好五连、满盘和棋、长连不判胜）。

## 验证

`tests/legacy_adapter_test.cpp`（CTest `legacy.five_api_smoke`，链接适配器 `five`）：`five_prepare → five_start_game → five_calc_next` 空盘走子、人类落子后 AI 回应合法且不占已落格、重启清盘、`limit=1`、sticky timeout、空指针保护、回调数据范围；实际运行通过（见 P2 报告）。P0 对照仍由 `p0.headless_smoke`/`p0.old_behavior`（旧引擎）覆盖。
