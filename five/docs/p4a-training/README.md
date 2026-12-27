# P4A A1 训练数据生成器与 trace 契约（C++ 侧）

范围：离线训练数据生成器 `five_train_gen`（可选构建，`FIVE_BUILD_TRAINING_TOOLS=ON`，**默认 OFF**；不链接进 `five_core`/`five_search`/`five_service`/`five` 运行时，不改变协议/schema 1.0.1，不改运行时依赖）。运行时协议/引擎语义保持 P2 交付 `09e1e1a` 不变。

## 1. 数据生成路径与选型

采用 **C++ headless 生成器**（`tools/five_train_gen.cpp`）：

- 直接使用 `RuleRegistry::builtin()` 的 `freestyle-gomoku` RuleSet（规则单一事实源）与已注册的 `classic-mcts` ClassicMctsEngine（`SearchEngine` 公共接口）逐步搜索，**双方每一步**（包括人类式候选点，不再只有 AI 着法）都产生 trace；
- 不引入 pybind11/Python 构建依赖；A1 不需要 Python 绑定，A4 若 Python PUCT 需要直接调用 RuleSet，再按需增加可选 pybind11 模块（不在本轮范围）；
- 引擎配置：`engine_id="classic-mcts"`、`threads=1`（规范集；允许 `--threads` 探索但只有 1 线程保证逐位可复现）、`max_simulations=S`（默认 200）、`max_candidates=225`（= 整个 action space，保证 `SearchResult.candidates` 含**所有 visits>0 的根子**，即完整根访问支持）、`rollout_policy=tactical|uniform` 默认 tactical；不设时间上限/深度上限；
- 选点：`--move-selection argmax`（默认，使用引擎 best_move）或 `temperature`（按根 visits^(1/T) 用独立确定性 RNG 采样）；`--policy-temperature`（默认 1.0）同时是训练 π 目标温度；
- seed 派生（manifest `search.seed_derivation="splitmix64-v1"`，与 AI P2 harness 的自对弈派生一致）：
  - `game_seed = mix64(master_seed ^ (game_index * 0x9E3779B97F4A7C15))`
  - `move_seed = mix64(game_seed ^ (ply * 0xD1B54A32D192ED03))`
  - `mix64` 为 SplitMix64 finalizer（实现见生成器）。

## 2. 训练 trace 契约（P4A A1 v1）

训练用记录 = AI 训练数据 `GameRecord`（core v1 字段：`schema_version=1`（整数）、`game_id/dataset_id/game_index/seed/spec/moves/result/final_hash/hash_version/engine_id/engine_version/evaluator_id/evaluator_version/model_id/model_version/model_sha256`）**加法扩展**：

| 字段 | 层级 | 语义 |
|---|---|---|
| `trace_scope` | 记录顶层 **且** 每个 `moves[i]` | 固定 `"full_root"`（训练记录）；P2 协议原始记录没有此字段/不改变语义 |
| `moves[i].root_visits` | 每步 | **完整根 visits 稀疏表** `[[action_index, visits_count], ...]`：全部 `visits>0` 的根子（任意合法点；不是仅 AI/候选子集），按 `action_index` **严格升序**、无重复、`count>=1`；`sum(count) == moves[i].simulations` |
| `moves[i].visits` | 每步 | 兼容 AI schema v0.3 的同名 P2 字段；在训练记录（`max_candidates=225`）中**与 `root_visits` 完全相同**（完整根支持）。P2 协议 `visits` 仍是候选子集（≤max_candidates），两者不可混用 |
| `moves[i].root_value` | 每步 | 根搜索值（行棋方视角，[-1,1]；来自 `SearchResult.root_value`） |
| `moves[i].simulations` | 每步 | 该步实际模拟数（= root_visits 计数之和） |
| `moves[i].elapsed_ms` | 每步 | **默认省略**（保证同 seed/options/`--created-at` 输出逐字节可复现）；`--emit-timing` 时写入真实引擎耗时（此后字节不可复现） |
| `trace_contract_version` | 记录顶层 | `"p4a-a1-v1"`（附加说明字段，可忽略） |

其他训练数据字段（`spec`/`result`/`final_hash`/`hash_version` 等）使用 core `GameRecord::to_json()` 的原生形状；每局写入前用 `core::replay_game_record` 重放校验（合法性/终局/结果/final_hash/规则 hash）。`evaluator_id`/`evaluator_version`/`model_id`/`model_version`/`model_sha256` 在训练记录中为空字符串（无 evaluator/model）。

**与 P2 的边界**：P2 协议 `get_record` 的 `moves[i].visits` 仍是“仅 AI 着法、报告候选（≤max_candidates）”，`root_visits`/`trace_scope` 不写入协议；训练数据由本生成器独立产出。AI 训练 schema 从 v0.3→v0.4 时建议把 `moves[i].root_visits` 设为训练必需（finished 局每步非空）、`trace_scope` 允许顶层或每步（本生成器两处都写），旧 `visits` 在训练记录中可继续作为等价的完整根表校验或按 v0.4 语义迁移。

## 3. 数据集输出（A1 交付）

`--out DIR` 写出：

- `games.jsonl`：每行一局（训练 GameRecord，含每步完整 `root_visits`/trace 字段）；
- `samples.jsonl`：每个非终局位置一行（`schema_version="1.0"`、`dataset_id`、`game_index`、`ply`、`side_to_move`、`board[225]`（0=空/1=白/2=黑）、`last_move`、`action_space_size=225`、`policy`（由 `root_visits^(1/T)` 归一化的稀疏 `[idx,prob]`，升序、和为 1）、`z`（行棋方视角：胜 +1/负 -1/和 0）、可选 `root_value`）；
- `manifest.json`：AI `dataset-manifest` schema 形状（`producer/rules/encoding/search/counts/shards/splits`），含 `search.trace_scope="full_root"`、`search.root_visits_field="moves[i].root_visits"`、`search.move_selection`、seed 派生、每个 shard 的 `sha256`（小写 64 hex）与 `bytes`、以及 `trace_contract` 说明对象（加法字段）。`search.evaluator_id/evaluator_version` 为 `"none"`（manifest 要求非空字符串）。

已知校验：用 AI 当前 `_team/reports/five-ai-prework/schemas/validate_training_data.py`（v0.3）执行 `validate-dataset`，本生成器 smoke 数据 **PASS（0 errors / 0 warnings）**；AI 发布 v0.4 schema/validator 后应补 `root_visits`/`trace_scope` 校验并复跑（AI 负责更新其目录；C++ 不修改 AI 目录）。

## 4. 构建/运行

```powershell
cd D:\Develop\github\Monte-Carlo\five
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\build.ps1 -Preset p4a-release -Test
# -> out\p4a\bin\five_train_gen.exe；CTest 9/9（含 training.train_gen_smoke）

# 复现数字字节级一致的 smoke（dataset_id/created-at 固定）：
.\out\p4a\bin\five_train_gen.exe --out D:\Develop\github\_team\artifacts\five\train-a1-smoke-20261227 ^
  --dataset-id five-freestyle-a1-smoke --games 2 --simulations 32 --seed 20261227 --created-at 2026-12-27T00:00:00Z

# 200 sims canonical smoke（1 局 40 手，约 17s，N150）：
.\out\p4a\bin\five_train_gen.exe --out D:\Develop\github\_team\artifacts\five\train-a1-canonical-200sims ^
  --dataset-id five-freestyle-a1-canonical --games 1 --simulations 200 --seed 20261227 --created-at 2026-12-27T00:00:00Z
```

`p4a-release` 预设：`FIVE_BUILD_P0_TOOLS=OFF`、`FIVE_BUILD_P1_CORE=ON`、`FIVE_BUILD_P2_SERVICE=OFF`、`FIVE_BUILD_TRAINING_TOOLS=ON`；构建产物在 `out/p4a`。普通 P0/P1/P2 预设不开启训练工具（`FIVE_BUILD_TRAINING_TOOLS` 默认 OFF），运行时目标与测试集合不增加训练代码。

## 5. A1 smoke 实测（2026-12-27）

- `train-a1-smoke-20261227`（2 局、32 sims、78 个位置、seed 20261227、created_at 2026-12-27T00:00:00Z，`producer.git_commit=94bfc16`、`git_dirty=false`）：重复两次 `games.jsonl`/`samples.jsonl`/`manifest.json` **逐字节一致**（sha256 前缀 `c4493cebb4af775d…` / `8d7c69ceafa5fdc9…` / `715d9f2a93495be8…`）；AI validator `VALIDATE-DATASET: PASS {"games":2,"samples":78,"shards":2,"errors":0,"warnings":0}`。
- `train-a1-canonical-200sims`（1 局、200 sims、40 手、黑 0/白 1 胜）：首步 `root_visits` 200 项、sum=200=simulations，每步 `root_visits` 非空（1..200 项），`root_value` 合法，`trace_scope="full_root"`；`final_hash=01773bfbe4f11bc8`，`seed=6871908771813880000`；AI validator 同为 `PASS`（0/0）；`games.jsonl` sha256 `b76fcfceee6023e9…`（116,770 B），`samples.jsonl` sha256 `b04190dd438ca46c…`（227,715 B）。
- 产物不进入 five 主仓，位于 `_team/artifacts/five/`（带 `SHA256SUMS.txt`/provenance README）；实现提交在本地分支 `feat/p4a-training`。

## 6. 与 AI/算法的对齐点（待确认，不阻塞生成器）

1. `root_visits` 定义与排序/求和已按 AI 计划与 Chief 裁定实现；`trace_scope` **顶层与每步都写**（加法兼容，AI v0.4 可择一校验）。
2. 训练记录 `visits` 在 `max_candidates=225` 下与 `root_visits` 相同；P2 协议 `visits` 保持候选语义不变。若 AI v0.4 希望训练记录中的 `visits` 保持“候选”或删除，请告知，生成器可加开关（默认保持 v0.3 兼容）。
3. `elapsed_ms` 默认省略（字节可复现）；A2/A4 若需要计时统计，可用 `--emit-timing` 另存非可复现探索集或由 manifest 记录外部计时。
4. Python 直接调用 RuleSet/ClassicMctsEngine 的 pybind11 绑定留给 A4 需求评估（A1 用 headless 生成器已满足数据产出与确定性要求）；如需绑定，C++ 可另立可选目标，不影响本分支。
