# five P1 接口与版本说明（冻结输入）

> 头文件是唯一真源：`include/five/version.hpp`、`include/five/core/*.hpp`、`include/five/search/*.hpp`。
> 本文件解释语义、所有权、版本与兼容策略；细节以头文件与测试为准。P1 只冻结接口/值类型/版本/契约与最小 mock，不实现 PUCT/NN/真实 MCTS（P2/P4）。

## 1. 版本常量（`five::version.hpp`）

| 常量 | 值 | 含义 / 何时递增 |
|---|---:|---|
| `kCoreApiVersion` | 1 | `five_core` 接口/值类型契约版本；破坏性变更或语义变更 +1 |
| `kSearchApiVersion` | 1 | 搜索/评估器接口契约版本（`EvaluatorCapabilities.api_version` / `EngineCapabilities.api_version`） |
| `kHashVersion` | 1 | 局面 Zobrist 哈希算法/规则状态范围；变动需重算 Golden 哈希向量 |
| `kRuleConfigSchemaVersion` | 1 | `RuleConfig` 字段集合/schema；加可选字段 minor 逻辑（v1 严格未知字段） |
| `kInputEncodingVersion` | 1 | 网络输入特征平面语义（4×15×15，见 §4） |
| `kGameSpecSchemaVersion` | 1 | `GameSpec` JSON schema |
| `kGameRecordSchemaVersion` | 1 | `GameRecord` JSON schema |

独立递增：`rule_version`（规则语义，如 `freestyle-gomoku` v1）、`config_hash`（配置内容）、`engine_version`/`evaluator_version`/`model_version`（实现/制品）。**不要混用**：`hash_version`=局面哈希；`config_hash`=规则配置内容；`schema_version`=某 JSON/数据结构 schema；`input_encoding_version`=网络特征；`rule_version`=规则语义；`api_version`=C++ 接口契约。

## 2. 核心类型（`five::core`）

### 2.1 `BoardGeometry`

- 方阵，5..19（`kMinBoardSize`/`kMaxBoardSize`）；默认 15；无效尺寸构造后 `valid()==false`。`action_space_size()=n²`。
- 动作索引：`index = y*n + x`，`x=idx%n`、`y=idx/n`；`Move{index}` 可经 `x(geometry)/y(geometry)` 无损互转；`Move::from_xy` 越界返回无效 Move。

### 2.2 `Position`（值语义、只读安全）

- 存储：固定最大 19×19 单元数组（`std::array<uint8_t,361>`）+ side/last_move/move_count + 缓存 hash；`sizeof(Position)` 约 400 字节以内，拷贝廉价（基准 32.9M/s）。
- 棋子编码沿用 legacy：`Empty=0 / White=1 / Black=2`；`Player{Black, White}`，转换函数 `to_stone/other/player_of/to_string`。
- 只读 API：`geometry()`, `stone_at(index)`, `stone_at_xy(x,y)`, `side_to_move()`, `last_move()`（`optional<Move>`）, `move_count()`, `position_hash()`, 相等比较、`to_json()/from_json()`。
- `apply_raw(Move)`：**仅供 RuleSet 实现/测试**的低层构造（检查边界/占用/盘满，不做轮次/终局/规则）；普通调用方（服务/搜索/UI）必须用 `RuleSet::apply`。
- 合法性/终局/胜负只经 `RuleSet`；`Position` 不内置规则。

### 2.3 `RuleConfig`、`RuleInfo`、`RuleSet`

- `RuleConfig`：参数与默认见 `rules.md`；`canonical_json()`、`config_hash()`、`from_json()`（严格）。`four_terminal` 字段仅遗留保留，不入 canonical JSON/hash，插件拒绝 true。
- `RuleInfo`：`rule_id, rule_version, config_schema_version, config(生效配置), config_hash, config_hash_alg="cjson-v1+sha256", hash_version, api_version`。
- `RuleSet`（抽象，实例不可变、并发只读安全）：`info()`, `geometry()`, `initial_position()`, `legal_moves(pos) -> Result<vector<Move>, RuleError>`（升序，终局空）, `is_legal(pos, move) -> Result<bool, RuleError>`, `apply(pos, move) -> Result<Position, RuleError>`, `terminal(pos) -> TerminalState{status, optional<Player> winner, reason}`, `position_hash(pos)`。
- `TerminalState`：`status ∈ {Ongoing, Win, Draw}`，`reason ∈ {None, Five, DrawFullBoard}`（字符串 `"win"`, `"draw"`, `"five"`, `"draw_full_board"`）。`terminal` 对非本规则几何的 Position 返回 Ongoing（前置条件：同规则 Position）。
- `Game`：持有 `const RuleSet*` 与历史栈；`play/undo/position/moves/terminal/can_undo`。undo 恢复精确 Position+hash；失败着法不改状态。

### 2.4 规则插件与注册表

- `RulePluginInfo`：`rule_id, rule_version, config_schema_version, api_version, display_name, description, capabilities, default_config, default_config_hash`。
- `RuleCapabilities`：棋盘/胜利长度范围、`draw_modes, first_players, forbidden_modes, openings, configurable_overline_win, has_forbidden, has_opening, supports_draw, symmetry_group("D4"), action_kind("place_stone")`。
- `RulePlugin`：`info()`、`validate_config(requested) -> Result<RuleConfig, RuleError>`（填默认+语义校验，返回生效配置）、`create(effective) -> Result<unique_ptr<RuleSet>, RuleError>`。
- `RuleRegistry`：`builtin()`（单例，首次使用显式 `register_builtin_rules()`，仅内置 `freestyle-gomoku v1`）；`register_plugin(shared_ptr<RulePlugin>, std::string* error)`（显式注册；空/重复/元数据非法拒绝）；`find(rule_id, version)`；`has_rule(rule_id)`；`list()`（按 id、version 排序）；`create_ruleset(rule_id, version, config)`（未知 id → `rule_not_found`；已知 id 未知版本 → `rule_version_unsupported`；配置错误透传插件错误）。注册表实例相互独立；服务/测试可创建局部注册表并通过工厂注入插件。

### 2.5 `Result` / `Span` / 错误

- `five::Result<T,E>`：`ok(value)` / `err(error)`，`is_ok()/is_err()`，`value()/error()` 访问（错用抛 `std::logic_error`）；`operator bool` 表示 ok。
- `five::Span<T>`：C++17 轻量只读视图（由 `std::vector<U>` 构造）；用于 `EvalRequest::legal_moves` 与 `evaluate_batch` 的请求数组。
- `RuleError{code, message, field}`；`EvalError{code, message, retryable}`；`SearchError{code, message, retryable}`；错误码见各 header 的 `rule_error_code` / `eval_error_code` / `search_error_code` 与 `rules.md` §6。字符串枚举稳定，后续只增不改名（破坏需升级 api_version）。

### 2.6 编码 v1（`encoding.hpp`）

- `kEncodingV1BoardSize=15`, `kEncodingV1Planes=4`, `kEncodingV1ActionSpace=225`, `kEncodingV1FeatureCount=900`。
- `encode_features_v1(const Position&) -> Result<vector<float>, RuleError>`：形状 `[4,15,15]`，plane-major（`plane*225 + idx`），索引 `y*15+x`，`float32` 仅 0.0f/1.0f：
  0. 行棋方自己的棋子；1. 对手棋子；2. 上一手 one-hot（空盘全 0）；3. 行棋方为黑则全 1.0，否则全 0.0。
- 不含合法掩码/禁手/启发式；策略输出端由评估器/引擎按 `legal_moves` mask。非 15×15 → `invalid_position`。任何语义变更必须升 `input_encoding_version` 并提供新 Golden。

### 2.7 `GameSpec` / `GameRecord`

- `GameSpec`：`schema_version(1), rule_id, rule_version, rule_config, config_hash, config_hash_alg, hash_version, input_encoding_version, api_version`；`from_rule(RuleSet&)`；JSON 往返；未知字段忽略（向前兼容）；必需字段类型/版本/`config_hash == rule_config.config_hash()` 校验。
- `GameResult`：`status("finished"|"unfinished"), winner("black"|"white"|"draw"|""), reason("five"|"draw_full_board"|""), plies`。
- `GameRecord`：`schema_version, game_id, dataset_id, game_index, seed?, spec, moves([{"move":idx},...]), result, final_hash(16 hex), hash_version, engine_id/version, evaluator_id/version, model_id/version/sha256`；`make_game_record(rules, game, meta)`；`from_json/to_json`；`replay_game_record(rules, record)` 校验规则 id/version/config hash/hash_version → 逐步 apply → 终局状态与 `result` 一致 → `final_hash` 一致；任何不一致返回明确 RuleError，不静默通过。

## 3. 搜索/评估器接口（`five::search`）

### 3.1 `JobContext` / `IClock` / `IProgressSink`

- `JobContext`：`cancelled() const noexcept`、`deadline() -> optional<steady_clock::time_point>`（线程安全只读）；`NullJobContext` 默认无取消；`SystemClock` 默认时钟；`IClock` 可注入 `SearchDependencies.clock`。**进度**独立为 `IProgressSink::on_progress(const SearchProgress&)`（串行回调、可丢、自洽快照；返回后不得再回调；回调抛异常不得破坏搜索）。P1 按 AI DIFF-09 采用「JobContext=取消/截止，IProgressSink=进度」；任务单中的「取消/截止/进度」由此二者共同覆盖。

### 3.2 `SearchConfig`（`search_config.hpp`）

```
schema_version=1
optional<uint32> time_limit_ms      // 软上限；>0；到点停止发起新工作，elapsed_ms 如实
optional<uint64> max_simulations    // >=1；经典引擎不超调（overshoot 由能力声明）
optional<uint32> max_depth          // 树深上限，root=0；>=1；不是固定深度
uint32 threads=1                    // 线程上限；>=1
optional<uint64> seed               // 0 是合法确定性种子；缺省由引擎生成并回写 seed_used
string engine_id                    // 空=由调用方选择；非空须匹配引擎
string evaluator_id, model_id       // 审计/回显，搜索层不加载模型
uint32 max_candidates=8             // >=1；结果候选上限
map<string, EngineOptionValue> engine_options // bool/int64/uint64/double/string；引擎按 capability schema 严格校验
```

- 至少一个有限预算（`time_limit_ms` 或 `max_simulations`）；`validate_search_config` 检查 schema_version/threads/max_candidates/time>0/sims≥1/depth≥1/预算存在，返回 `optional<SearchError>`。
- `SearchError` 稳定码：`invalid_config`, `invalid_position`, `engine_not_found`, `engine_version_unsupported`, `evaluator_incompatible`, `evaluator_failed`, `out_of_memory`, `internal`；`retryable` 标志。
- 服务层负责难度档→有效配置、安全上限钳制、模型/规则解析与回退（P2）；P1 的 mock 对未知 `engine_id`/非空 `engine_options` 返回错误，不静默忽略。

### 3.3 `SearchResult` / `SearchStats` / 进度

- `SearchStats`：`elapsed_ms`、`simulations`、`optional<uint64> evaluations`（无评估器为空/不读）、`nodes`（含根 ≥1）、`depth`（实际达到的最大树深，root=0）、`nps = simulations*1000/elapsed_ms`（elapsed=0→0）、`threads_effective`（1..threads）、`seed_used`（总是回写）。
- `StopReason`：`terminal | time_limit | max_simulations | max_depth | cancelled | deadline`（字符串 `to_string`）。
- `MoveStat`：`move, visits, q(根行棋方视角 [-1,1]), prior(根噪声前 [0,1]), score(引擎根选择分数)`；`candidates` 按 visits 降序、move index 升序，最多 `max_candidates`。
- `SearchResult`：`optional<Move> best_move, candidates, optional<float> root_value, optional<vector<Move>> pv, stats, stop_reason` + 身份 `engine_id/version, evaluator_id/version, model_id/version/sha256, fallback_used, fallback_reason`。
  - 根非终局且有合法着法 → **必须**返回合法 `best_move`（含零模拟/取消/截止/极短预算；建议按引擎声明的确定性回退，P2 经典引擎用「最小动作索引」或最高 prior）。
  - 根终局 → `best_move` 空、`candidates` 空、`stop_reason=terminal`、`nodes>=1`。
  - 取消/截止是正常结果（带合法 best 与统计），不是错误；硬错误走 `Result::error`。
- `SearchProgress`：`best_move, candidates, stats, engine_id, engine_version`（无 stop_reason）；同一搜索内计数单调不减、自洽；P1 mock 在返回前发 1 次。

### 3.4 `IEvaluator`

- 唯一入口：`evaluate_batch(Span<const EvalRequest> requests, JobContext& ctx) -> Result<EvalBatchResult, EvalError>`；空批→空结果不报错；取消→`cancelled`；返回 items 与 requests **同序同长**、`request_tag` 回填。
- `EvalRequest{const Position* position, const RuleSet* rules, Span<const Move> legal_moves, uint32 request_tag}`；调用方保证非终局、合法着法非空；评估器防御性校验（空指针、空/重复/越界 legal_moves、终局、action space 不匹配）。
- `EvalItem{request_tag, float value, vector<float> priors}`。
- `EvaluatorCapabilities`：`evaluator_id, evaluator_version, api_version, has_policy, has_value, supports_batch, max_batch_size, thread_safe, deterministic, input_encoding_version, action_space_size, policy_semantics="priors_masked_normalized", value_perspective="side_to_move"`。
- 语义：`has_value` 时 value∈[-1,1]、行棋方视角；`has_policy` 时 priors 长度 = action_space_size，非法索引**精确 0**，合法索引非负且和 `1 ± 1e-5`，无 NaN/Inf；失败整批返回 `EvalError`（`invalid_request/encoding_mismatch/model_not_found/model_hash_mismatch/backend_unavailable/inference_failed/out_of_memory/cancelled/internal`）；不实现规则、不加载模型路径（由服务注入实例）。
- P1 提供 `UniformEvaluator`（`uniform-v1` 1.0.0）：has_policy=true（合法均匀）、has_value=true（恒 0，满足视角对称）、supports_batch、thread_safe、deterministic、action_space_size=225；仅作契约测试替身/最小 heuristic，不代表棋力。

### 3.5 `ISearchEngine`

- `EngineCapabilities`：`engine_id, engine_version, api_version, depth_semantics("upper_bound"|"exact"|"not_applicable"), uses_evaluator, requires_value, requires_policy, supports_cancel, supports_deadline, supports_progress, max_simulations_overshoot_bound, selection_policy, option_schema(vector<EngineOptionSchema>), threads_supported, determinism_profile`。
- `SearchDependencies{const RuleSet* rules; IEvaluator* evaluator; IClock* clock}`（均注入；`rules` 必填；不读文件/不查模型注册表/无全局状态）。
- `ISearchEngine::search(root, config, deps, ctx, IProgressSink*) -> Result<SearchResult, SearchError>`；`search()` 不抛异常穿越边界；可重入/每次调用自包含（P2 引擎实现须满足并发隔离）。
- P1 提供 `MockSearchEngine`（`mock-p1` 1.0.0）：不做树搜索；终局→terminal、无 best；非终局→最小合法 index 为 best、`max_candidates` 个合成候选（visits 递减），`simulations=1, depth=1`（`max_depth=1` 时 stop_reason=max_depth），取消/过期 deadline 返回 cancelled/deadline + 合法 best，seed=0 合法且可复现；用于 P1 契约测试与 P2 服务测试替身。**真实 `ClassicMctsEngine` 在 P2 实现**。

## 4. 确定性与预算语义（对齐 AI §6.3）

| 场景 | 承诺 |
|---|---|
| `seed` + `threads=1` + 以 `max_simulations` 为生效预算 + 确定性评估器 + 同一构建/平台 | `best_move`、`candidates`（visits/q/prior/score/顺序）、`simulations`、`nodes`、`depth`、`seed_used` 一致；`elapsed_ms`/`nps` 不承诺 |
| `threads>1` 或时间预算先到 | 返回合法 best、统计自洽、遵守预算/取消；不承诺逐位复现 |
| 非确定性/批组成敏感评估器 | 仅统计一致 |
| 取消/截止 | 不承诺复现；仍返回合法 best（若存在合法着法） |

`time_limit_ms` 是软上限（停止发起新工作；允许一个在途批次/rollout 超调）；`max_simulations` 的 overshoot 由引擎能力声明（P2 经典引擎目标 0）；`max_depth` 是树深上限（root=0，`depth_semantics="upper_bound"`），rollout 深度属于 P2 `engine_options`，不与 `max_depth` 复用。

## 5. 兼容与弃用

- **加可选字段/枚举值/能力**：保持 api_version，次版本号按需递增；旧读取器忽略未知可选字段（GameSpec/GameRecord 已如此）；RuleConfig 保持严格（拼写错误要暴露）。
- **删除/改名/语义变化**：升对应版本（`kCoreApiVersion`/`kSearchApiVersion`/`rule_version`/`hash_version`/`input_encoding_version`/schema_version），提供迁移说明与版本化 Golden 向量；旧记录按记录的版本复现或显式迁移。
- **弃用流程**：先标注 deprecated → 兼容期（至少一个次版本/阶段）→ 文档说明 → 移除；旧 `include/five.h` C API 在 P2 转 legacy 适配器，P1 保持可构建（见 `legacy-and-migration.md`）。
- **P1 → P2 已知扩展点**：`ClassicMctsEngine`/引擎注册表/`GameService`/协议 v1（P2）；`PuctMctsEngine`/`OnnxNNEvaluator`/`ModelRegistry`/`InferenceBackend`（P4）；训练数据 manifest/samples（P4A）；`ThreadPool` 注入（P2 以向后兼容方式补入 `SearchDependencies` 或引擎自建有界线程并 join）；`SearchConfig` JSON schema（P2 协议层）。
