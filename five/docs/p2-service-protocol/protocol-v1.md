# five 协议 v1 使用说明（定稿）

Canonical schema：`protocol/schema/v1/protocol.schema.json`（revision 1.0.1，2026-12-27）。fixtures：`protocol/fixtures/v1/`。版本协商：客户端 `hello.protocol_version` 主版本必须为 1；服务端支持 `1.0`，主版本不符返回 `unsupported`（`details.supported_versions=["1.0"]`）；同主版本（如 `1.9`）服务端回 `1.0`。

## 信封与传输

```json
{"v":1,"kind":"cmd|resp|evt","id":1,"name":"hello","session":"s1","payload":{}}
```

- `id`：**客户端生成**的正整数，仅用于把 `resp` 关联到命令；服务端 `request_id` 是另一套服务级正整数（只在搜索事件/`GameRecord` 中出现）。`id` 与 `request_id` 不混用。
- `session`：命令可带 `session` 指定会话（缺省=当前会话），响应/事件带所属 `session`。
- `v`：协议主版本，当前 1；信封 `v!=1` 的命令 → `unsupported`（`details.supported_versions`）。
- 未知字段：入站**忽略**（命令 payload/信封均可有额外字段）；未知命令名 → `unsupported`；未知 `kind`（非 `cmd`）忽略；畸形 JSON → `evt error`（`parse_error`），连接继续可用。
- 传输：stdio NDJSON（一行一个信封；`five_server --transport stdio`；stdin EOF 时排空活动搜索后退出）或本机 WS（`five_server --transport ws --port N`；文本帧=一个信封；127.0.0.1、无 TLS/鉴权、`Origin` 不校验；帧支持分片/扩展长度/ping-pong/close；单帧上限 4 MiB）。
- 未知事件（未来服务端新增）：客户端必须忽略并记录，不得崩溃。

## 命令（P2 范围）

| 命令 | 关键 payload | 响应 data | 事件（`resp` 之后，除特别说明） |
|---|---|---|---|
| `hello` | `protocol_version`、`client{name,version}`、`capabilities[]`、可选 `accept_encodings` | `protocol_version`、`server`、`capabilities`（交集）、`session`、`rules[]`、`engines[]`、`models[]`、`difficulties[]`、`default_game`、`limits`、`feature_flags` | 无 |
| `new_game` | `game{rule_id,rule_version?,rule_config,players,first_player?,search?,seed?}` | `state` | `state`（同版本；旧会话活动搜索的 `search_finished(cancelled,superseded)` 在响应**之前**） |
| `make_move` | `x,y,expected_version` | `state_version` | `move_made` → `state` → 终局时 `game_over` |
| `request_ai` | `expected_version?`、可选 `search` | `request_id` | `state(ai_thinking,active_request_id)`（同步）→ 之后 `thinking`* → `search_finished` → `move_made` → `state` → 可选 `game_over` |
| `request_hint` | `expected_version?`、可选 `search` | `request_id` | 无同步 state；之后 `thinking`* → `search_finished(purpose=hint)`；**不落子、不改 state_version** |
| `analyze` | — | — | P2 未启用：`unsupported`（逻辑保留，仅能力预留） |
| `cancel` | `request_id?` 或 `all?` | `{cancelled:bool}` | 匹配且取消：`search_finished(outcome=cancelled,cancel_cause=user)`；若取消的是 `ai_move`：再发 `state`（回 `ai_turn`、无落子、state_version+1） |
| `undo` | `expected_version`、`plies?` | `{applied_plies,state_version,state}` | 若被活动搜索挡住：`search_finished(cancelled,superseded)` **在响应前**；响应后 `state`（新版本） |
| `set_options` | `expected_version?`、`search?`、`players?` | `search?`(生效配置) / `players?` | 仅 `players` 实际变更时：`state_version+1` + `state`；若活动搜索被取代：`search_finished` 在响应前。含规则字段 → `requires_new_game` |
| `get_state` | — | `state` | 无 |
| `get_legal_moves` | `expected_version?` | `state_version`、`side_to_move`、`moves[]` | 无 |
| `get_record` | — | `record` | 无 |

`hello` 必须是第一条命令；否则其他命令（含未知命令）一律 `not_ready`。`hello` 重发幂等并复用当前会话。`new_game` 每次创建**新会话**（D-03）；旧会话不可再访问（`session_not_found`），其活动搜索被 `superseded` 取消且不产生迟到落子。

## state_version 与事件顺序（D-04）

- `state_version` 仅在产生新快照时 +1：`new_game`=1；AI 搜索开始 `ai_thinking` +1；AI 落子 +1；取消进行中的 `ai_move` 回 `ai_turn` +1；`make_move` +1；`undo` +1；`players` 实际变化 +1。
- **`thinking` 不是状态，不产生/不递增 state_version**；`hint` 搜索不改变 state_version、不落子、不产生 state 事件。
- 带 `expected_version` 的命令在过期时返回 `version_conflict`（`details.current_state_version`、`error.state_version`）。`make_move`/`undo` 的 `expected_version` 必填；`request_ai`/`request_hint`/`set_options`/`get_legal_moves` 可选。
- 固定事件顺序：`new_game`: resp → state；`make_move`: resp → move_made → state → (game_over)；AI 完成：resp → state(ai_thinking) → thinking* → search_finished → move_made → state → (game_over)；显式取消：resp → search_finished → state(仅 ai_move)；被取代（undo/new_game/set_options players）：search_finished 在 resp 之前；undo 成功：resp → state。
- **使用说明（G7）**：客户端**不要**在收到 `search_finished` 后立即发送带 `expected_version` 的下一条命令；先等待该搜索对应的 `state` 事件（或 `move_made`+`state`）并采用新的 `state_version`。前端 `waitForState()` 已实现。

## 错误模型

错误响应：`payload={ok:false,error:{code,message,retryable,details?,request_id?,state_version?}}`。错误码（稳定集，**可扩展**：客户端必须容忍未知 `code`，按 `message`/`details` 降级显示）：

`parse_error`（以 `evt error` 发出，无响应 id）、`invalid_request`、`not_ready`、`unsupported`、`unknown_rule`、`unknown_engine`、`unknown_model`、`invalid_config`、`out_of_range`、`version_conflict`、`illegal_move`、`not_your_turn`、`game_over`、`search_in_progress`、`requires_new_game`、`session_not_found`、`engine_failed`、`internal`。

`details` 关键字段：`field`（配置/参数错误）、`current_state_version`（版本冲突）、`active_request_id`（search_in_progress）、`supported_versions`（协议版本不支持）、`reason`（如 undo 的 `no_human_move`）、`ply_count`（plies 超历史）。

## 搜索语义与结果

- `SearchConfig` 字段：`schema_version`(1)、`engine_id`、`evaluator_id?`、`model_id?`、`difficulty?`、`time_limit_ms?`、`max_simulations?`、`max_depth?`、`threads?`、`seed?`(uint64 十进制字符串，规范无前导零)、`max_candidates`、`engine_options?`。未知 `engine_options` 由引擎拒绝（`invalid_config`）。
- 难度预设（服务层）：`easy` 200ms/300 模拟/深度 16/1 线程；`medium` 800ms/1500 模拟/深度 32/min(2,核)；`hard` 2500ms/6000 模拟/深度 64/min(4,核)；候选上限 8。显式 `search` 覆盖预设字段。详细语义见 `search-and-difficulty.md`。
- 安全上限：`hello.limits` 给出 `time_ms{min,max,default}`、`max_simulations{min,max}`、`max_depth{min,max}`、`threads{min,max}`（`max`=逻辑核数）；请求越界一律 `out_of_range` 拒绝（不钳制）。`max_candidates` Range [1,225] 同样校验（hello 额外附 `max_candidates`；协议请求字段可被 schema 校验）。
- `search_finished` 必填：`request_id,purpose,state_version,outcome,best,candidates,stats`。`purpose` 枚举 `ai_move|hint|analyze`；`outcome` 枚举 `completed|cancelled|error`；`stop_reason` 枚举 `terminal|max_simulations|time_limit|max_depth|cancelled|deadline`；`cancel_cause` 枚举 `user|superseded|shutdown`。`best`/`pv`/`root_value` 可为 null/缺省（取消误差/错误时 `best` 可能为 null）。
- `stats` 字段：`elapsed_ms, simulations, evaluations?, nodes, depth, nps, threads_effective, seed_used(字符串), engine_id, engine_version?, evaluator_id?, evaluator_version?, model_id(string|null), model_version?, model_sha256?, fallback_used, fallback_reason(string|null)`。`evaluations` 对经典 MCTS 为 `nullopt`（省略）。
- **`effective_search` 是实际生效配置**（本次合并难度/显式覆盖/默认预算后的 SearchConfig，含解析后的 engine/model）；**`limits_applied` 是服务端强制上限表**（`time_limit_ms_max`、`max_simulations_max`、`max_depth_max`、`threads_max`、`max_candidates_max`）——G4 定稿。两者不可混读。
- 取消/错误时 `search_finished` 仍带 `stats`（若引擎已返回结果则用真实 stats；否则给最小统计：elapsed_ms 实耗、simulations=0、nodes=1、depth=0、nps=0、threads_effective=1、seed_used=配置 seed 或 0），`error` 对象带 `code/message/retryable/request_id/state_version`。
- 模型/评估器回退：请求未知/不可用/不兼容模型/评估器 → 回退 `classic-mcts`，`search_finished.stats` 中 `model_id=null`、`fallback_used=true`、`fallback_reason∈{model_not_found,model_unavailable,evaluator_unavailable,evaluator_incompatible,evaluator_not_used}`；`effective_search` 同步为实际回退配置。默认 classic 不消费 evaluator（`uses_evaluator=false`）。
- 固定 seed + `threads=1` + `max_simulations`（或可复现预算）→ 逐位可复现；`seed` 缺省时使用时钟派生并回写 `seed_used`（不保证跨运行相同）。

## StateSnapshot / GameRecord（G1/G3/G5）

- `StateSnapshot` 必填含 `move_count`（= `move_history` 长度；waiting=0）与既有 `session,state_version,rule_id,rule_version,rule_config,geometry,cells,side_to_move,phase,last_move,move_history,legal_moves,players,result`；`phase` 枚举 `waiting|human_turn|ai_turn|ai_thinking|game_over`；`active_request_id` 仅在 `ai_thinking` 时为请求 id，否则 null；`rule_config` 为 canonical 规则配置对象；`position_hash` 为 16 位十六进制（等待态可省略），不输出 `server_time_ms`（保持事件确定性）。
- `undo` 响应 data **必须含完整 `state`**：`{applied_plies,state_version,state}`；默认语义（G3 定稿）：
  - 省略 `plies`：撤销人类棋手最近一手及其后的所有着法（AI 已回应通常 2；AI 未回应 1；双人 1）；无人类棋手着法 → `invalid_request`，`details.reason="no_human_move"`；终局同规则；活动搜索先取消（`superseded`，事件在响应前）。
  - 显式 `plies`：正整数且 ≤ 历史手数（否则 `invalid_request`）；允许终局后悔棋。
  - UI 按 UX 可在 `ai_thinking` 中禁用悔棋；服务端仍按上述语义执行。
- `GameRecord`：`moves[i]` 基础字段 `ply,color,x,y,source`（+ `request_id?`）；**仅 AI 着法**可带可选搜索 trace：`visits`（稀疏 `[[action_index,visits],...]`，报告候选、最多 `max_candidates`，visits>0）、`root_value?`、`simulations?`、`elapsed_ms?`；人类着法省略。`search_stats[]`（可选；有 AI 搜索落子时）每项 `{ply,request_id,stats}`。`engine_ids`/`model_ids` 始终输出（无搜索时为空数组）；有 `search_stats` 时输出 `engine_id,engine_version,evaluator_id,evaluator_version,model_id,model_version,model_sha256`（无 evaluator/model 时为 null）。`seed` 为 uint64 字符串；`final_hash` 16 hex；`result` 终局为对象、否则 null。完整每步训练 trace（含全根 visits）的扩展字段预留在 P4A 前向兼容处理。
- `GameResult`：`state_version,winner(black|white|draw),reason(string),draw_reason?(string),winning_cells?[],foul?`。**`reason` 与 `draw_reason` 为可扩展字符串**（v1 现有 `five`/`draw`、`full_board`；未来禁手等插件可新增，客户端必须容忍未知值）；`winner` 为封闭枚举。

## 决策台账

- P1 前端 D-01..D-14 与 P2 前端 D-01..D-23 全部按 Chief 裁定/本文件收敛：request_id 服务端；显式 `request_ai` + `ai_turn`（不自动 AI）；每次 `new_game` 新会话；`state_version` 规则；canonical schema 由 C++ owner 维护；`purpose/color`；seed 字符串；errors 带 request_id/state_version；取消不落子/预算耗尽 completed；`cancel_cause`；`engine_failed`；`undo` 新默认（G3，替代早先“默认 1 手”的建议）；`hint` 必做、`analyze` capability 预留。
- AI 契约：`moves[i].visits/root_value/simulations/elapsed_ms` 命名在 P2 定稿（见 G5）；ClassicMctsEngine `rollout_policy/rollout_depth` 选项、`uses_evaluator=false`、`max_depth` 早停、线程/nodes 口径、worker 异常 `internal` 见 `search-and-difficulty.md`。
