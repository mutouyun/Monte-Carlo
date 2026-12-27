# P2 应用服务、线程与协议（交付说明）

P2 在 P1 规则内核（`five_core`）与搜索/评估器契约（`five_search`）之上新增：

- **线程安全应用服务**：`GameService` / 会话（GameSession）/ 异步搜索任务（SearchJob），服务级 `request_id`、会话级 `state_version`、取消/取代、进度节流、重开隔离、连接断开清理；工作线程由 reaper 与析构统一 join，**无 detached / 全局单例线程**。
- **协议 v1 定稿**：信封 `v/kind/id/name/session?/payload`、`hello` 能力协商、稳定错误码、未知字段忽略、未知命令 `unsupported`、版本化 JSON Schema 与 fixtures；传输与协议解耦。
- **传输**：stdio NDJSON（`five_server --transport stdio`，EOF 时排空活动搜索后退出）与 Windows 本机 WebSocket（`five_server --transport ws --port N`；仅 127.0.0.1、无 TLS/无鉴权，本地开发用途）。WS 仅在 Windows 实现（P2 平台优先 Windows；非 Windows 返回明确错误，见风险）。
- **ClassicMctsEngine**（`classic-mcts` v1.0.0）：UCT 经典 MCTS 基线；**RuleSet 驱动的战术 rollout/urgency**（`rollout_policy=tactical|uniform`，默认 tactical）、难度预设与安全上限、固定 seed/预算可复现。
- **legacy C API 适配器**：`include/five.h` 的 `five_prepare/five_start_game/five_calc_next` 转调新规则层 + ClassicMctsEngine，不复制规则；旧引擎仅作为 P0 对照静态库 `five_legacy_old` 保留。
- **测试/基准/健壮性**：CTest 16 项（Windows P2 预设；含 P0/P1 回归）、AI 独立 harness、WS E2E、自对弈/满盘和棋/模型回退、five.bench/1 基准。

## 构建与测试

```powershell
cd D:\Develop\github\Monte-Carlo\five

# P2 一键构建 + 全部 CTest（Windows，MSVC + Ninja；必需）
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\build.ps1 -Preset p2-release -Test

# 产物目录 out\p2\bin
.\out\p2\bin\five_server.exe --transport stdio
.\out\p2\bin\five_server.exe --transport ws --port 0   # 打印 FIVE_WS_LISTENING port=<N>；stdin EOF 退出
.\out\p2\bin\five_p2_bench.exe > p2-bench.json

# 协议 schema/fixtures 校验（零依赖 Node）
node protocol\validate-fixtures.mjs
node protocol\validate-ndjson.mjs protocol\fixtures\v1\server-session.ndjson --allow-unknown-events
```

CTest（`p2-release`）：`p0.headless_smoke`、`p0.old_behavior`、`rules.units`、`rules.config`、`rules.golden_cases`、`rules.golden_encoding`、`rules.property_random`、`rules.contract_plugin`、`search.contract_mock`、`rules.cli_selfplay`、`p2.classic_mcts`、`p2.service_protocol`、`p2.service_concurrency`、`legacy.five_api_smoke`（P2 适配器冒烟）、`p2.ws_e2e`（Windows）、`protocol.canonical_fixtures`、`protocol.server_session_schema`（找到 Node 且有 live 抓取文件时）。

## 协议 v1 定稿与 G1–G8（前端消费端复核结论）

Canonical schema：`five/protocol/schema/v1/protocol.schema.json`（revision **1.0.1**，2026-12-27 G1–G6 更新）；fixtures：`five/protocol/fixtures/v1/`（48 valid + 25 invalid + live `server-session.ndjson`）。C++ 协议 owner 维护；`$id=urn:five:protocol:v1:schema`。详见 [protocol-v1.md](protocol-v1.md) 与 `five/protocol/README.md`。

- **G1 `move_count`**：已补。`StateSnapshot.move_count` 为必填整数（`move_history` 长度；waiting=0），schema、fixtures 与 live 输出一致；`p2.service_protocol` 断言。
- **G2 未知命令 error 响应**：已补通用错误响应变体 `resp_error_generic`（`ok:false` + `ProtocolError`，任意 `name`），顶层消息联合从 `oneOf` 调整为 `anyOf`（避免已知命令错误同时命中具体变体与通用变体）；fixtures 新增 `resp_error_unknown_command`；live 抓取含 `name:"fly"` 响应，`validate-ndjson.mjs` 全过。
- **G3 `undo` 默认步数（Chief 裁定）**：省略 `plies` 时撤销**人类棋手最近一手及其后的所有着法**（AI 已回应=2 手，AI 未回应/双人=1 手）；人类尚未落子（如双 AI 或仅 AI 开局后）返回 `invalid_request` + `details.reason="no_human_move"`；有活动搜索先取消（`cancel_cause=superseded`，事件在响应前）；终局后悔棋同规则；显式 `plies` 仍支持并按历史校验（0/超历史 → `invalid_request`）。成功响应数据为 `{applied_plies, state_version, state}`（完整新状态）；`events_after` 再发同版本 `state` 事件。schema `UndoData` 已要求 `state`；测试见 `p2.service_protocol` 的 `test_new_game_move_undo_record`、`test_g3_undo_default_and_model_fallback`、`test_draw_full_board_and_undo`；前端可按 UX 在思考中禁用悔棋，但服务端语义已实现。
- **G4 `limits_applied` 语义**：`limits_applied` 是**服务端强制上限表**：`time_limit_ms_max`、`max_simulations_max`、`max_depth_max`、`threads_max`、`max_candidates_max`；本次**实际生效配置**看 `effective_search`（含解析后的 engine/model/evaluator/预算/seed）。schema 已显式声明这些字段，fixtures 与 live 一致。超过上限一律 `out_of_range`（带 `details.field`）**拒绝，不静默钳制**；与 `hello.limits` 一致（时间 [1,60000] 默认 1000、模拟 [1,5000000]、深度 [1,64]、线程 [1,逻辑核数]、候选 [1,225]）。
- **G5 `get_record` 最终决定**：`GameRecord.engine_ids` / `model_ids` **始终输出**（无搜索时为空数组）；当 `search_stats` 非空时，`engine_id/engine_version` 为字符串，`evaluator_id/evaluator_version/model_id/model_version/model_sha256` **总是输出且允许 null**（schema 已改 `["string","null"]`）。每次 AI 落子：`moves[i]` 追加**可选**搜索 trace 字段 `visits`（稀疏 `[[action_index, visits], ...]`，仅报告候选、最多 `max_candidates`；严格 visits>0）、`root_value`（可选 number）、`simulations`、`elapsed_ms`；人类着法省略这些字段；`search_stats[]` 仍按 AI 手次给 `{ply, request_id, stats}`（含 fallback/identity 信息）。训练 schema 所需完整每步 visits 留作 P4A 兼容扩展（可选字段已预留）；已同步 AI/算法更新其校验器（不改 AI 目录）。
- **G6 enum**：封闭值集在 schema 使用 `enum`：`purpose`（ai_move/hint/analyze）、`phase`（waiting/human_turn/ai_turn/ai_thinking/game_over）、`stop_reason`（terminal/max_simulations/time_limit/max_depth/cancelled/deadline）、`cancel_cause`（user/superseded/shutdown）、`outcome`（completed/cancelled/error）、`source`（human/ai）、`color`/`side_to_move`（black/white）、`winner`（black/white/draw）、`PlayerSpec.type`（human/ai）。**可扩展字符串**：`reason`（v1 目前 `five`/`draw`，未来禁手/超时等规则插件可扩展）、`draw_reason`（v1 `full_board`）、`error.code`（稳定已知集见 protocol-v1.md §错误码，未来可扩展）；客户端**必须容忍未知值**（不得因未知枚举字符串崩溃）。`EngineCapabilities.depth_semantics`/`selection_policy`/`determinism_profile` 同样按可扩展字符串处理。
- **G7**：已写入 [protocol-v1.md](protocol-v1.md) 与前端使用说明：**不要从 `search_finished` 事件立即发送带 `expected_version` 的下一命令；先等待该搜索对应的 `state` 事件（或 `move_made`+`state`），再发送下一条命令**。服务端事件顺序固定，但 stdio 分块/浏览器异步下按事件顺序推进更稳妥。
- **G8 覆盖范围**：本仓库测试覆盖位置见下表；`forbidden`（连珠禁手）在 P2 范围外——`freestyle-gomoku` 仅提供 `forbidden="none"`，hello 能力字段体现，禁手规则插件留待后续；不做虚假覆盖声明。

| G8 项 | 覆盖位置（测试/文档） |
|---|---|
| WS 真实联调（两客户端、文本帧扩展长度、错误、并发活跃搜索） | `p2.ws_e2e`（`tests/ws_e2e_test.cpp`，真实 TCP/WS 握手+帧） |
| 并发请求拒绝/`search_in_progress`、取消、思考中重开/悔棋 | `p2.service_protocol`、`p2.service_concurrency` |
| 和棋（满盘 `full_board`）与终局后悔棋 | `p2.service_protocol::test_draw_full_board_and_undo`（225 手固定无五连着色） |
| 分析 `analyze` 不支持 | `p2.service_protocol`（`unsupported`） |
| 模型不可用回退 classic + fallback 上报 | `p2.classic_mcts`（解析/回退矩阵）、`p2.service_protocol`（`nn-preview` → `fallback_used=true` / `model_not_found`） |
| 重连/断开清理 | `p2.service_concurrency::test_disconnect_during_thinking`（断开取消并等待、之后新连接可用） |
| 旧会话/旧消息/双版本/旧 `expected_version` | `p2.service_protocol`（`session_not_found`、`version_conflict`、v2 命令 `unsupported`、非 `cmd` 忽略、旧事件不串会话） |
| 禁手规则 | P2 范围外（freestyle 无禁手；规则插件扩展点见 P1 文档与 G6 可扩展 reason） |

## 文件与测试证据

- 服务/协议：`include/five/service/*.hpp`、`src/service/{model_registry,search_resolution,game_service,ws_server}.cpp`；传输工具 `tools/five_server.cpp`。
- 引擎：`include/five/search/{classic_mcts,engine_registry}.hpp`、`src/search/{classic_mcts,engine_registry}.cpp`；规则层加法接口 `RuleSet::winning_line` / `RuleSet::winning_moves`（`include/five/core/ruleset.hpp`、`src/core/freestyle_ruleset.cpp`；均带默认实现、向后兼容；规则逻辑只在规则层）。
- UI 适配器：`src/legacy/five_adapter.cpp`；旧引擎保留为 `five_legacy_old`（P0 对照工具链接）。
- 测试：`tests/{classic_mcts_test,service_protocol_test,service_concurrency_test,ws_e2e_test,legacy_adapter_test}.cpp`、`tests/p2_test_client.hpp`。
- 协议：`protocol/schema/v1/protocol.schema.json`、`protocol/schema/mini-schema-validator.mjs`、`protocol/validate-fixtures.mjs`、`protocol/validate-ndjson.mjs`、`protocol/capture-server-session.mjs`、`protocol/fixtures/v1/*`。
- 结果与四段式报告：`D:\Develop\github\_team\reports\five-p2\`（`README.md`、`alignment.md`、`results/`）。
- 其它专题：`search-and-difficulty.md`、`benchmark-and-robustness.md`、`legacy-adapter.md`。

## 约束与已知风险

- 本地分支 `feat/p2-service-protocol`、本地提交，不 push、不改 remote、不重写历史。
- Windows 是 P2 硬门禁；WebSocket 服务器仅 Windows（Winsock）实现；服务/协议核心与测试（除 WS 测试）是标准 C++17，可在 Linux 编译（本机 Linux 环境不可用，**未在 Linux 实测**，如实列为 ENV 风险）。
- Windows TSAN 不可用；P2 用并发/取消/重开/断开压力测试 + 锁序/线程生命周期代码审查作为等价检查，**不声称 TSAN 通过**。ASAN/健壮性实际结果见 `benchmark-and-robustness.md`（以实际运行记录为准）。
- 协议 WS 仅本地、无 TLS/鉴权/Origin 校验；不要暴露到不可信网络。
- ClassicMctsEngine 是 P2 基线，不是高难度 AI；P4 的 high/master 将映射到 PUCT/NN（见 `search-and-difficulty.md`）。
