# 规则说明：freestyle-gomoku v1（five_core）

> 适用范围：`five_core` 默认规则 `freestyle-gomoku` 版本 1（`include/five/core/rule_plugin.hpp` 注册的内置插件）。目标口径来自设计文档 v1.1 决策记录 4/6/8 与 Chief 的 P1 任务单（A5：`overline_win=false` 默认、`four_terminal` 不入默认配置）。
> 旧引擎的 `over()`/`simulation()`/`steps` 行为（活四判胜、满盘无和棋、占用覆盖等）只存在于 `src/` legacy 与 `p0.old_behavior` 对照测试，**不属于本规则**。

## 1. 参数（`RuleConfig`）

| 字段 | 类型 | 默认 | freestyle v1 允许值 | 说明 |
|---|---|---|---|---|
| `schema_version` | uint32 | 1 | 1 | 配置 schema 版本；不兼容值拒绝 |
| `board_size` | uint32 | 15 | 15 | v1 固定 15×15；5..19 的 schema 范围预留给未来插件 |
| `win_length` | uint32 | 5 | 5 | v1 固定恰好 5 连 |
| `overline_win` | bool | **false** | false/true | false = 恰好连五胜（长连不判胜）；true = 连续 ≥ win_length 即胜（供插件/实验配置；例如 mock 默认 true） |
| `first_player` | string | `"black"` | `"black"` | 黑先 |
| `draw` | string | `"full_board"` | `"full_board"` | 满盘无五连为和棋 |
| `forbidden` | string | `"none"` | `"none"` | 无禁手（Renju 后续独立插件） |
| `opening` | string | `"none"` | `"none"` | 无开局规则（Swap2 等后续插件）；自由规则不限制首手天元 |
| `four_terminal`（仅遗留） | bool | false | 必须 false | 不进入 canonical JSON/hash；`true` 被插件以 `unsupported_rule_feature` 拒绝。保留字段只为对照 P0；新规则不得使用 |

**配置校验顺序**：`RuleConfig::from_json`（严格 JSON：未知字段/类型错误/范围/`schema_version`）→ `RulePlugin::validate_config`（规则语义：上面允许值）。未知 `rule_id` → `rule_not_found`；已知 id 未知版本 → `rule_version_unsupported`；**不静默回退**。

`RuleConfig` 的 canonical JSON 键序固定为 `board_size, draw, first_player, forbidden, opening, overline_win, schema_version, win_length`，无空白；缺省与显式默认等价。`config_hash = "sha256-cjson-v1:" + sha256(canonical_json)`。默认 hash：

```
sha256-cjson-v1:cea0901168d5b27f10f501bb4391df663dd27224f473978bea52eb4d632d110e
```

`overline_win=true` 的 hash 为 `sha256-cjson-v1:a931af14715f39abee631c3775c1f0cc202283401cb00074b8a6ea035a9f8cc6`。

## 2. 初始局面与合法着法

- 初始：空盘 15×15，`side_to_move = Black`，`move_count = 0`，`last_move = nullopt`。
- `Move` 为 `{index}`；`index = y * 15 + x`（`(0,0)` 左上，中心 `(7,7) = 112`）。
- `legal_moves(position)`：终局时返回空列表；否则返回所有空点的 `Move`，**按 action index 升序**；数量 = 225 − `move_count`。
- `is_legal(position, move)`：越界/已占用/终局 → `false`；位置几何与规则不符 → `invalid_position` 错误。
- `apply(position, move)`：若局面已终局 → `game_over`；若 `move` 无效/越界/已占用 → `illegal_move`；否则返回**新** `Position`（不改入参）：落当前行棋方棋子、切换 `side_to_move`、`last_move=move`、`move_count+1`、增量更新 Zobrist hash。

## 3. 终局判定

对当前盘面沿 4 个方向（横、纵、两条对角）扫描每个连续同色连段：

- 连段长度满足：`overline_win=false` 时 `length == win_length(5)`；`overline_win=true` 时 `length >= win_length` → 该颜色胜，`status=Win`、`winner=该颜色`、`reason=Five`。
- 否则若 `move_count == 225` → `status=Draw`、`winner=nullopt`、`reason=DrawFullBoard`。
- 否则 `status=Ongoing`。

要点：

- **活四/四子不算胜**：连续 4 子（如 `_xxxx_`）不是终局。与旧 `board::over()` 的 `_xxxx__` 判胜不同；旧行为只在 P0 对照。
- **长连（≥6）**：默认 `overline_win=false` 不判胜；一手中同时把两段连成 6 子也不判胜（`tests/core_golden_test.cpp` 的 `overline-six-ongoing`）。`overline_win=true` 时才判胜。
- **恰好五连**：连续 5 子即胜（无论两端是否有空/被堵，也不要求“活五”）。
- 若同一盘面同时出现两色五连（合法对局不可达；只有人为构造/错误数据）实现取“最后落子方颜色”为胜者；文档化为未定义输入。
- 终局后 `legal_moves` 为空、`is_legal` 恒 false、`apply` 返回 `game_over`，不会继续落子。

这四条为 P1 验收重点（Golden 见 `golden.md`）。

## 4. 和棋

15×15 共 225 手填满且无任何符合口径的五连 → `Draw / DrawFullBoard`，无 winner。测试用 2-着色 `color(x,y) = ((x + 2y) mod 4) < 2`（113 黑 / 112 白，四个方向最长同色连段均为 2）逐手合法地填满全盘：前 224 手保持 Ongoing，第 225 手进入 Draw（`golden` 与 `rules.units` 均覆盖）。

## 5. 哈希与 undo

- `Position::position_hash()` 为 Zobrist 64-bit（`hash_version = 1`）：异或每颗子的 `piece[color][index]`、白方行棋时的边键、`last_move` 键（无则为不加）、棋盘尺寸键。表由固定 splitmix64 种子常量生成，跨进程稳定。`apply_raw` 增量更新必须等于 `compute_position_hash()` 全量重算（每步测试）。
- `RuleSet::position_hash(position)` 返回 `position.position_hash()`（规则实现可覆盖，v1 同值）。
- `Position` 是紧凑值类型、不存历史。**undo 由 `Game` 提供**：`Game::play` 入栈旧 Position，`Game::undo` 弹出并精确恢复 Position 与 hash；失败着法不改状态；空历史 undo 返回 `invalid_request`。测试覆盖每手 undo/replay 与整局 undo 回初始。
- `Position` JSON 字段：`api_version, board, board_size, hash_version, last_move, move_count, position_hash, side_to_move`；反序列化会校验长度、格子取值、`move_count` 与占用数一致、`last_move` 指向已占用格、并重算 hash 必须等于 `position_hash`。

## 6. 错误码（core，稳定字符串）

| code | 场景 |
|---|---|
| `illegal_move` | 越界 / 已占用 / 无效 Move / 盘满 |
| `game_over` | 终局后 `apply` |
| `invalid_position` | 位置几何不匹配、Position JSON 非法/哈希不符等 |
| `invalid_config` | 一般配置错误（预留） |
| `invalid_config_value` | 字段取值/类型/schema_version 不合法（带 `field`） |
| `unsupported_rule_feature` | 请求了未支持的能力（如 `four_terminal=true`） |
| `unknown_field` | RuleConfig/Position JSON 未知字段 |
| `invalid_json` | JSON 语法错误/非对象 |
| `rule_not_found` | 未注册的 rule_id |
| `rule_version_unsupported` | 已注册 id 但不支持的版本 |
| `config_rule_mismatch` | GameSpec/GameRecord 的 config_hash/规则版本/版本字段与规则或重算不符 |
| `invalid_request` | 非法调用（如空历史 undo） |
| `internal` | 预留 |

## 7. 扩展：新增规则插件

实现 `five::core::RulePlugin`（`info()` 元数据 + 能力；`validate_config()` 归一化/校验；`create()` 工厂返回 `RuleSet`），再 `RuleRegistry::register_plugin()` 注册即可；调用方（CLI/服务/测试/搜索）不变。已有 `mock-gomoku v7` 验证：只注册、与内置共用 `tests/support/rule_contract_suite.hpp` 契约（55 项以上检查，含恰好五连、overline 按配置、满盘和棋、undo/hash、JSON 往返）。后续 `renju`/`swap2` 等按同样方式接入，并通过升 `rule_version`/独立 `rule_id` 进入记录与协议能力列表；改变胜负/默认语义必须升版本。
