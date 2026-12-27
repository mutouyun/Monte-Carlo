# five 协议 v1 canonical 资产

本目录是协议 v1 的唯一权威协议资产（C++ 协议 owner 维护；前端/Harness 从此处取快照）：

- `schema/v1/protocol.schema.json`：canonical JSON Schema，`$id=urn:five:protocol:v1:schema`，schema revision **1.0.1**（2026-12-27，G1–G6 更新）。
- `schema/mini-schema-validator.mjs`：零依赖校验器子集（随 canonical 资产分发）。
- `fixtures/v1/valid-cases.json`（48 条）、`invalid-cases.json`（25 条）、`golden-valid.ndjson`（48 行，与 valid-cases 一一对应）、`server-session.ndjson`（`five_server --transport stdio` 真实抓取的 39 行会话）。
- `validate-fixtures.mjs`：校验 valid/golden/invalid；`validate-ndjson.mjs`：校验任意服务端 NDJSON（`--allow-unknown-events` 可按客户端策略跳过未知事件）。
- `capture-server-session.mjs`：重新抓取 `server-session.ndjson`（先构建 p2-release；默认使用 `out/p2/bin/five_server.exe`）。
- `stdio-gateway-smoke.mjs`：P3a 本地网关风格 `five_server --transport stdio` smoke（CRLF、异常恢复、`--eof-grace-ms 0` 立即取消回收、默认 EOF 排空）；CTest 名称 `p3.stdio_gateway`。

```powershell
# 在 five/ 目录
node protocol\validate-fixtures.mjs
node protocol\validate-ndjson.mjs protocol\fixtures\v1\server-session.ndjson --allow-unknown-events
```

## 1.0.1 相对消费端草案（v0.2）的变更（2026-12-27 定稿）

1. `$id`/`title`/`description` 元数据与 canonical 命名。
2. **G1**：`StateSnapshot.move_count` 必填（`move_history` 长度）。
3. **G2**：新增 `resp_error_generic`（任意命令名、`ok:false` 的错误响应）；顶层消息联合改为 `anyOf`（避免已知命令错误同时匹配具体与通用变体）；新增 `resp_error_unknown_command` valid fixture。
4. **G3**：`UndoData` 增加必填 `state`（完整 StateSnapshot）；fixtures 的 undo 响应同步。
5. **G4**：`SearchFinishedPayload.limits_applied` 明确为上限表对象（`time_limit_ms_max`、`max_simulations_max`、`max_depth_max`、`threads_max`、`max_candidates_max`，`additionalProperties:true`）；fixture 与 live 一致；`effective_search` 仍是本次实际配置。
6. **G5**：`MoveRecord` 增加可选每步 trace：`visits`（`[[action_index,visits],...]`）、`root_value`、`simulations`、`elapsed_ms`（AI 着法才输出）；`GameRecord` 的 `engine_id/engine_version/evaluator_id/evaluator_version/model_id/model_version/model_sha256` 允许 null（有搜索时总是输出）；`engine_ids`/`model_ids` 始终输出。
7. **G6**：封闭值集使用 enum（purpose/phase/stop_reason/cancel_cause/outcome/source/color/side_to_move/winner/player.type 等）；`reason`/`draw_reason`/`error.code` 保持可扩展字符串，客户端必须容忍未知值（详见 `docs/p2-service-protocol/protocol-v1.md`）。
8. 顶层 `anyOf` 语义：一条消息可同时满足多个分支也仅需至少一个分支；各具体 `resp_*` 仍只接受对应命令名的成功/失败载荷。

`reason` 等可扩展字段的文档化取值与 G1–G8 结论见 `docs/p2-service-protocol/README.md` 与 `protocol-v1.md`。
