# Golden 说明（P1）

> 真源：`five/tests/golden_vectors.hpp`（规则 Golden 局面、Zobrist 哈希向量、encoding v1 向量）。测试：`rules.golden_cases`、`rules.golden_encoding`、`rules.config`（config_hash 向量）。
> 哈希向量并非在实现内部“自证”：规则案例的期望 hash 与 encoding 期望 SHA-256 由一份**独立 Python 参考实现**（splitmix64 Zobrist + sha256 + `struct.pack('<900f')`）按同一规范计算后固定；`config_hash` 也用 Python `hashlib` 独立复核。

## 1. 版本绑定

- 局面哈希：`hash_version = 1`（`kHashVersion`）。
- 编码：`input_encoding_version = 1`（`kInputEncodingVersion`）。
- 规则：`freestyle-gomoku` v1（配置 schema 1）。
- 任何哈希算法、规则语义（胜负/和棋/规则状态影响哈希）、编码平面/归一化/坐标映射变化，必须递增对应版本并**有意更新**本文件与 `golden_vectors.hpp` 的 pinned 值（在提交说明中记录）。

## 2. 规则 Golden 局面（11 条；`rules.golden_cases`，122 checks）

每条案例检查：所有着法被接受、终局只在最后一步发生、`status/winner/reason`、`Position` 实际 hash == pinned hash、缓存 hash == 全量重算 == `RuleSet::position_hash`、Position JSON 往返且规范 JSON 稳定。完整着法序列见 `golden_vectors.hpp`。

| golden id | 局面/关键点 | 期望 status / winner / reason | hash（16 hex） |
|---|---|---|---|
| `empty` | 空盘黑先 | ongoing / — / — | `e27307f5ddaeee8b` |
| `center-black` | 黑 (7,7) | ongoing | `994e6b3be7e6c70d` |
| `midgame-six` | 6 子固定中盘 | ongoing | `96d77c36137f3b8e` |
| `open-four-ongoing` | 黑 `_xxxx_` 活四 | **ongoing**（不判胜） | `f4bc40ba9af98f9c` |
| `exact-five-black` | 黑横向恰好连五 | win / black / five | `7aeaf37fac409c18` |
| `overline-six-ongoing` | 一手连成 6 子（白子分散） | **ongoing**（overline_win=false） | `3c2a1b497cb46e33` |
| `overline-six-configured-win` | 同上，config `overline_win=true` | win / black / five | `3c2a1b497cb46e33` |
| `exact-five-white` | 白横向恰好连五 | win / white / five | `3d66842f97cfab97` |
| `diagonal-five-black` | 黑对角恰好连五 | win / black / five | `e4cbb86bde6acae6` |
| `full-board-minus-one` | 224 子（2-着色），一空 | ongoing | `b929965e890dd07e` |
| `full-board-draw` | 225 子满盘无五连 | draw / — / draw_full_board | `b60aeaf1268b8c76` |

> 说明：伪造/重叠落子会被 `RuleSet::apply` 拒绝，所以早期测试中“5 个同色 dummy 子排成一行”的构造被改为**分散摆放**（白 dummy 行 14 的列 0,4,8,12,2；黑 dummy 行 0 的列 0,4,8,12,2），避免在目标着法之前出现另一方五连。v1 规则语义（恰好五连）与胜负判定因此也顺带覆盖“对手不能误赢”。

## 3. 配置 hash 向量（`rules.config`）

| 向量 | 值 |
|---|---|
| 默认 canonical JSON | `{"board_size":15,"draw":"full_board","first_player":"black","forbidden":"none","opening":"none","overline_win":false,"schema_version":1,"win_length":5}` |
| 默认 `config_hash` | `sha256-cjson-v1:cea0901168d5b27f10f501bb4391df663dd27224f473978bea52eb4d632d110e` |
| `overline_win=true` hash | `sha256-cjson-v1:a931af14715f39abee631c3775c1f0cc202283401cb00074b8a6ea035a9f8cc6` |

测试断言：`{}` ≡ 显式默认 ≡ 键序/空白不同 → 同 hash；改 `overline_win` → 不同 hash；未知字段（含 `four_terminal`）→ `unknown_field`；非法类型/范围 → `invalid_config_value`；SHA-256 标准向量（`"abc"`、`""`）。

## 4. encoding v1 向量（10 条；`rules.golden_encoding`，81 checks）

对每个局面 `encode_features_v1` 得到 900 个 float32，按**小端**字节序列做 SHA-256。每例还检查：仅 0.0f/1.0f、plane0+plane1 == move_count、plane2 one-hot 数 == last_move 存在性、plane3 == 225 当且仅当黑方行棋。

| encoding id | 说明 | features SHA-256（float32 LE） |
|---|---|---|
| `empty` | 空盘黑行棋 | `9bb6cd97bb780620b58c54da1a44cd4c97abe14229692de506c5147fe7d4878b` |
| `center` | 黑 (7,7)，白行棋 | `32a851588a909eec6fcb3f860104da7f4d839f95c257dbce14eaab750f63b6ce` |
| `midgame-six` | 6 子中盘 | `6a16dabeef2ab72cafb861fc332de3e4bce7cfb9bf9fa85573c7f1e20a4a61e1` |
| `open-four` | 活四局面 | `cfddc1b37d3f29999b386a7f5515a4ed8da0cffa06ac6ec383248e3b31121848` |
| `exact-five-black` | 黑连五终局（仍可编码） | `f97d87d1fa4ad1b8d71a7362c3266ff366344c932b29ee80076069eeae723f1a` |
| `overline-six` | 6 连局面（白行棋） | `2d6fc92f51a56649653295f94dd4e4065f93499eef6bf055aaf2bd4327ca3549` |
| `exact-five-white` | 白连五终局 | `04da53d7e83f1766e1cb7ad29087152ebb8905fc401546026303b206a6a287a6` |
| `diagonal-five-black` | 黑对角连五 | `ff5d78d1f4445246346c5e2429ae080088a0f439eff5d555847d6e973217f242` |
| `full-board-minus-one` | 224 子 | `41fb6be7121757b5da5943d5a8e62b828b064165544c27d039683096764eadc0` |
| `full-board-draw` | 225 子满盘 | `24fc3c55cec333b00bca393bf4437a41c678eada633630c6d2742f9d2873cd5b` |

CLI 可复算单个序列（结果与上表一致；供 AI 侧 Python 参考编码器对照）：

```powershell
out\p1\bin\five_core_cli.exe encoding --moves 112
→ input_encoding_version=1 action_space_size=225 planes=4 shape=[4,15,15] dtype=float32 little_endian_sha256=32a85158...
```

> 跨语言等价约定：`float32` 小端；数值只有 0/1 故无舍入差异；坐标 `idx = y*15+x`；平面顺序与 `encode_features_v1` 一致。Python 侧参考实现（AI 后续交付）必须给出同一批 SHA-256。

## 5. 更新流程（变更 Golden 时）

1. 确认是**有意**语义变化（规则/哈希/编码），递增对应版本：`rule_version` / `hash_version` / `input_encoding_version`，在 `version.hpp` 与文档同步。
2. 用独立参考实现（Python 或旧版本可执行）重算 pinned 值；不要仅从当前实现输出复制（避免把 bug 固化为 Golden）。
3. 更新 `tests/golden_vectors.hpp`、本文件，运行 `rules.golden_cases` / `rules.golden_encoding` / `rules.config` / `rules.contract_plugin` / `rules.property_random` 全绿。
4. 在提交说明与报告记录旧→新差异及影响面（缓存、训练数据、模型 encoding 绑定）。
