# ClassicMctsEngine、SearchConfig 语义与难度/上限

## 引擎身份与能力

- `engine_id="classic-mcts"`、`engine_version="1.0.0"`；`depth_semantics="upper_bound"`；`uses_evaluator=false`、`requires_value=false`、`requires_policy=false`。
- `threads_supported=true`；`supports_cancel/deadline/progress=true`；`max_simulations_overshoot_bound=0`（模拟预算不超调）；`selection_policy="visits_desc_action_index_asc; fallback_min_action_index"`；`determinism_profile="threads=1;simulation_budget;deterministic_rollouts;rollout_policy=tactical(default)|uniform(option)"`。
- `option_schema`（2 项，hello 会公布）：
  - `rollout_policy`：`tactical`（默认）或 `uniform`（仅对照/回归；P2 门禁使用 tactical）。
  - `rollout_depth`：整数 0..64，默认 8；rollout 前 N 步使用战术策略，其余步骤均匀随机。
- 未知 `engine_options` 或非法取值 → `invalid_config`。

## 规则单一事实源

引擎只通过 `RuleSet` 接口读取合法着法/终局/胜利信息，不复制规则：

- P1 既有：`legal_moves`、`is_legal`、`apply`、`terminal`、`position_hash`。
- P2 加法接口（带默认实现，源码兼容）：
  - `winning_line(position)`：协议 `winning_cells`。
  - `winning_moves(position, player)`：假设 `player` 下一手时所有立即成五的空点。默认实现保守（仅 `player==side_to_move` 时遍历合法着法 + apply + terminal）；`FreestyleGomokuRuleSet` 覆盖为线性几何扫描（含 `overline_win` 语义：恰好五连 vs ≥5）。
- 规则层新增方法不改变既有行为，`config_hash`/Golden 向量不变。

## 搜索算法（经典 MCTS + 战术 rollout/urgency）

- 树：UCT（`c=sqrt(2)`），节点保存 `Position`/`Move`/`mover`/`parent`/`depth`/`legal_count`/`children`/`visits`/`value_sum`；按 `legal_moves` 升序扩展；完全扩展后 UCB 选子，平局按 move index 升序。
- Rollout：从叶节点用 `RuleSet` 合法着法与终局判定；仅 Win 时按节点行棋方视角 ±1，和棋 0；rollout 每 16 步检查取消/deadline；`search()` 返回后不再触发回调。
- **tactical rollout（默认，`rollout_policy=tactical`）**：rollout 的前 `rollout_depth`（默认 8）步：
  1. 当前行棋方存在立即成五点（`winning_moves`）→ 选其一（多个时按 RNG 均匀，确定性）；
  2. 否则对手存在立即成五点 → 选其一堵住；
  3. 否则按局部密度加权随机（3×3 内权重 4、5×5 内权重 1、中心倾向；只用 `Position` 占用与合法着法，不判断胜负）。
  之后步骤回到均匀随机合法着法。
- **tactical 选择/urgency**（仅 tactical；`uniform` 完全关闭以下行为）：
  - 浅层节点（`depth < 8`）选择时：若行棋方有立即成五点则强制走其子；否则若对手有立即成五点则强制堵其子；若该子尚未展开则直接创建并前进一步（不再用 UCB 稀释）。
  - **根节点 urgency 先验**：根存在“落子后产生 ≥2 个己方立即成五点”的合法着法（开放四/双四等）时，根选择优先在这些着法中（按 RNG 均分）；仅在根没有立即胜负/堵点时生效。
  - 判定全部通过 `RuleSet::winning_moves`，规则知识留在规则层。
- `uniform` 策略：纯 UCT + 均匀随机 rollout（P2 前行为），保留作对照与回归，不作为 P2 门禁。
- 预算/停止优先级：`cancelled` > `deadline` > `time_limit`（软）> `max_depth`（上限）> `max_simulations`（精确不超调）> 终局根 `terminal`。
- **`max_depth` 是上限不是目标**：达到上限即早停（`max_depth=1` 只做 1 次模拟，`stop_reason=max_depth`）；在树达到该深度前仍受其它预算约束。默认无深度上限（难度预设的 max_depth 属预设；服务安全上限 64）。
- `time_limit_ms` 为软上限（每步模拟前检查，单次 rollout 可能略超）；`max_simulations` 为硬预算（overshoot bound 0，按 worker 配额确定分配）。
- 终局根：`best_move` 缺省、`candidates=[]`、`simulations=0`、`nodes=1`、`depth=0`、`stop_reason=terminal`。
- 候选：根子按 `visits` 降序、move index 升序，最多 `max_candidates`；`best`=最高访问根子（平局最小 index）；没有访问子时回退 `legal_moves.front()`。
- **统计口径（PF-07c）**：
  - root-parallel：每 worker 独立树/配额；合并 `simulations=Σ`、`nodes=1+Σ(nodes_w−1)`（各树节点数之和，共享根只计一次）、`depth=max`、根子按 move 聚合。
  - `evaluations=nullopt`（经典 MCTS 不调用 evaluator，不输出该字段）。
  - `seed` 缺省：搜索开始时刻的单调时钟计数与常量异或派生，并回写 `stats.seed_used`；显式 seed 原样回写。
  - 线程：`threads` 为上限；`workers=min(threads,max(1,hardware_concurrency))`；有 `max_simulations` 时再与预算取 min（至少 1）；`threads_effective=workers ≤ threads`。所有 worker 线程在 `search()` 返回前 join，**无 detached、无全局线程池/单例**；`SearchDependencies` 不注入线程池（自建有界线程并 join）。引擎实例无共享可变状态，可并发 `search()`。
  - worker 线程异常：不吞成空结果；join 后返回 `SearchError{code=internal,retryable=false}`（保留其余已完成 worker 的局部结果不再合并，对外统一 internal 错误）；外层 try/catch 同样转 `internal`。
- 进度：`thinking` 约 100 ms 节流；`threads=1` 由搜索线程直接生成；`threads>1` 由各 worker 上报最新根统计，在共享互斥下聚合后串行回调（根只计一次、candidates 按 visits 降序/idx 升序聚合、best 为第一候选，simulations/nodes/depth/elapsed_ms 单调），全部 worker 在 `search()` 返回前 join 并封闭回调，不存在返回后迟到回调；完成至少一次（极快搜索在返回前补一次）；取消/deadline 后不再补发进度（已发出的中间进度保留）。
- **evaluator 自洽（PF-07a）**：`uses_evaluator=false`，不调用注入的 evaluator，也**不回显** evaluator 身份（避免误报）；服务层对 classic 请求模型按回退规则上报（`evaluator_not_used` 等）。

## 已通过的固定战术集（AI/算法 v1 套件，8 例）

| 用例 | 类别 | 预算（simulations） | 期望 best | 结果 |
|---|---|---|---|---|
| tac-001-win-in-1-black | 成五（黑） | 1000 | 108/113 | PASS |
| tac-002-win-in-1-white | 成五（白） | 1000 | 67/142 | PASS |
| tac-003-block-win-in-1-black | 堵成五（黑） | 1000 | 113 | PASS |
| tac-004-block-win-in-1-white | 堵成五（白） | 1000 | 113 | PASS |
| tac-005-create-open-four-black | 做开放四 | 2000 | 109/113 | PASS |
| tac-006-double-four-black | 唯一双四 | 3000 | 112 | PASS |
| tac-007-exact-five-over-overline-black | 恰好五连 vs 长连陷阱 | 2000 | 106 | PASS |
| tac-008-win-now-over-block-black | 先胜后堵 | 1000 | 108/113 | PASS |

固定 seed=20261227、threads=1、max_candidates=8、默认 tactical；预算采用套件 `min_simulations_hint`（逐例如上，无需提高）。`uniform` 保留对照，不属于门禁。AI 独立 harness 对当前工作树实际运行（`-TacticalSims 1000 -ReproSims 200 -SelfplayGames 2 -SelfplaySims 32 -Runs 2`）：`[SUMMARY] checks=359 failures=0 tactical_pass=8/8 det_pass=10/10`、`deterministic_runs_match=True`、`engine_options=2`；报告见 `_team/reports/five-p2/results/ai-harness-summary.txt`。

## 难度预设与上限（P2 口径）

- `easy`：200 ms、300 模拟、深度 16、1 线程；`medium`（默认）：800 ms、1500 模拟、深度 32、min(2,核) 线程；`hard`：2500 ms、6000 模拟、深度 64、min(4,核) 线程；均 `classic-mcts`、`max_candidates=8`。难度只是服务层预设（不进入引擎配置字段），显式 `search` 覆盖。
- 服务级安全上限（`SearchLimits`/`hello.limits`）：`time_ms [1,60000]`（默认 1000）、`max_simulations [1,5000000]`、`max_depth [1,64]`、`threads [1,逻辑核数]`、`max_candidates [1,225]`。**超限按 `out_of_range` 拒绝（带 details.field），不钳制**；无任何预算时补 `time_limit_ms=limits.default_time_ms`。
- `limits_applied` = 上限表（`*_max`）；`effective_search` = 本次实际生效配置（G4）。
- 演进（P4+）：`high`/`master` 计划映射 PUCT+NNevaluator；classic 继续作为低/中难度与无模型/无评估器回退；`advanced`/`master` 当前未提供（P2 只接受 easy/medium/hard），P4 补齐时在 hello 增加并同步文档/协议小版本。模型缺失/不可用/不兼容时回退 `classic-mcts` 并上报 `fallback_used/fallback_reason`；classic 下模型请求回退为 `evaluator_not_used`。

## 服务层线程与并发模型（等价健壮性检查）

- 锁序（固定）：连接互斥（串行化命令）→ 会话互斥（`state_version`/历史/活动任务）→ 任务互斥（finalize/取消标志）→ worker 容器互斥。worker 完成时不持容器锁阻塞 reaper；取消/重开/断开由命令线程在会话锁内 takeover 并等待 `engine_done`，worker 的 natural finalize 再取会话锁时看到 `finalized/command_takes_over` 直接返回（不会迟到落子/发事件）。
- 线程生命周期：worker 由 reaper 按 `done` join；`GameService` 析构取消/等待活动引擎后置 `shutting_down` 并 join reaper；无 detached、无全局线程。
- 并发测试：`p2.service_concurrency`（两客户端并发搜索/取消其一、4 线程会话压力、思考中断开、重开/取消/悔棋循环）、`p2.service_protocol`（search_in_progress、取消幂等、旧会话隔离、版本冲突）、`p2.ws_e2e`（真实 WS 两客户端与活跃搜索期间另一客户端可用）。
