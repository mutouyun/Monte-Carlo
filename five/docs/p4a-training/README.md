# P4A A1/A2 训练数据生成器与 trace 契约（C++ 侧）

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
| `moves[i].trace_scope` | 每步（AI v0.4 规范位置） | 固定 `"full_root"`（训练记录）；P2 协议原始记录没有此字段/不改变语义 |
| `moves[i].root_visits` | 每步 | **完整根 visits 稀疏表** `[[action_index, visits_count], ...]`：全部 `visits>0` 的根子（任意合法点；不是仅 AI/候选子集），按 `action_index` **严格升序**、无重复、`count>=1`；`sum(count) == moves[i].simulations` |
| `moves[i].visits` | 每步 | 保持 **P2 候选语义**：按 `visits` 降序、相同 `visits` 按 `action_index` 升序、最多 `max_candidates` 条。训练记录固定 `max_candidates=225`，所以**集合与 `root_visits` 相同、顺序按候选规则**（不是 `action_index` 升序的拷贝）；P2 协议 `visits` 同一规则、可为候选子集 |
| `moves[i].root_value` | 每步 | 根搜索值（行棋方视角，[-1,1]；来自 `SearchResult.root_value`） |
| `moves[i].simulations` | 每步 | 该步实际模拟数（= root_visits 计数之和） |
| `moves[i].elapsed_ms` | 每步 | **默认省略**（保证同 seed/options/`--created-at` 输出逐字节可复现）；`--emit-timing` 时写入真实引擎耗时（此后字节不可复现） |
| `trace_scope` | 记录顶层（附加） | 固定 `"full_root"`，仅为兼容说明保留；AI v0.4 GameRecord schema `additionalProperties=true`，校验与训练以每步 `moves[i].trace_scope` 为准 |
| `trace_contract_version` | 记录顶层 | `"p4a-a1-v1"`（附加说明字段，可忽略） |

其他训练数据字段（`spec`/`result`/`final_hash`/`hash_version` 等）使用 core `GameRecord::to_json()` 的原生形状；每局写入前用 `core::replay_game_record` 重放校验（合法性/终局/结果/final_hash/规则 hash）。`evaluator_id`/`evaluator_version`/`model_id`/`model_version`/`model_sha256` 在训练记录中为空字符串（无 evaluator/model）。

**manifest `trace_contract`（AI v0.4 固定 7 键，生成器原样输出）**：

```json
{"training_scope":"full_root","root_visits_field":"root_visits","trace_scope_field":"trace_scope","root_visits_order":"action_index_ascending","p2_candidate_field":"visits","p2_candidate_order":"visits_desc_action_index_asc","per_move_field":"moves[i]"}
```

**与 P2 的边界**：P2 协议 `get_record` 的 `moves[i].visits` 仍是“仅 AI 着法、报告候选（≤max_candidates）”，`root_visits`/`trace_scope` 不写入协议；训练数据由本生成器独立产出。AI 训练 schema v0.4 已冻结：finished 局每步要求 `trace_scope="full_root"` + 非空 `root_visits`；`visits` 保持候选顺序且为 `root_visits` 的同 count 子集（`max_candidates=225` 时集合相等、顺序按候选规则）。

## 3. 数据集输出（A1 交付）

`--out DIR` 写出：

- `games.jsonl`：每行一局（训练 GameRecord，含每步完整 `root_visits`/trace 字段）；
- `samples.jsonl`：每个非终局位置一行（`schema_version="1.0"`、`dataset_id`、`game_index`、`ply`、`side_to_move`、`board[225]`（0=空/1=白/2=黑）、`last_move`、`action_space_size=225`、`policy`（由 `root_visits^(1/T)` 归一化的稀疏 `[idx,prob]`，升序、和为 1）、`z`（行棋方视角：胜 +1/负 -1/和 0）、可选 `root_value`）；
- `manifest.json`：AI `dataset-manifest` schema 形状（`producer/rules/encoding/search/counts/shards/splits`），含 `search.trace_scope="full_root"`、`search.root_visits_field="moves[i].root_visits"`、`search.move_selection`、seed 派生、每个 shard 的 `sha256`（小写 64 hex）与 `bytes`、以及上述 7 键 `trace_contract`。`search.evaluator_id/evaluator_version` 为 `"none"`（manifest 允许非空字符串；classic 教师无评估器）。顶层附加 `shard: {game_index_offset, games}` 记录本次生成覆盖的全局局号区间（根 schema 允许额外属性）。
- `SHA256SUMS.txt`：生成器自动写出（按 `games.jsonl`、`manifest.json`、`samples.jsonl` 排序，小写 64 hex + 两空格 + 文件名，LF）；生成器输出的 `manifest.json` 已含各文件哈希，本文件供 `sha256sum -c` 直接核对。

已知校验：AI `_team/reports/five-ai-prework/schemas/validate_training_data.py`（v0.4）执行 `validate-dataset --dir DIR`，本生成器 smoke（含 run2）与 canonical 数据均 **PASS（0 errors / 0 warnings）**。C++ 侧另有 `tools/training-trace-contract-check.mjs`（零依赖）断言 `root_visits` 严格升序、`visits` 候选顺序、同 count 子集与 `trace_contract` 7 键，并注册为 CTest `training.trace_contract_smoke`；生成器内部对每步做同样的断言。

### 3.1 A2 分片并行与合并（固定 seed / 1000 局）

`--game-index-offset N`（默认 0）让多个 `threads=1` 进程并行生成**同一全局数据集**的连续局号区间：`game_seed`、`game_id`、`game_index`、sample `game_index` 都按全局局号（offset + 本分片序号）计算，`dataset_id`/`master_seed`/`created-at`/搜索配置保持完全一致。每局只依赖 `master_seed` 与全局 `game_index`，不依赖前面已生成的局，因此分片拼接与单进程结果一致。

1000 局 × 200 sims × tactical 的 4 分片方案（分片目录放 `_team/artifacts/five/datasets/<full-id>/shards/shard-{0..3}`，合并到 `<full-id>/`）：

```powershell
$gen = 'D:\Develop\github\_team\artifacts\five\tools\five_train_gen-<commit>-win64.exe'
$common = @('--dataset-id','five-p4a-a2-teacher-1000x200-20261227','--simulations','200','--seed','20261227',
            '--threads','1','--rollout-policy','tactical','--move-selection','argmax','--policy-temperature','1.0',
            '--created-at','2026-12-27T00:00:00Z')
# 4 个进程并行（建议各写独立日志；每片约 250 局，预计 1~1.5h/4 进程并行，实测为准）
& $gen --out shards\shard-0 --games 250 --game-index-offset 0   @common
& $gen --out shards\shard-1 --games 250 --game-index-offset 250 @common
& $gen --out shards\shard-2 --games 250 --game-index-offset 500 @common
& $gen --out shards\shard-3 --games 250 --game-index-offset 750 @common
# 合并（零依赖 Node；顺序可任意，脚本按 game_index 排序并校验无缺口/无重叠）
node tools\merge-training-shards.mjs --out <full-dir> shards\shard-0 shards\shard-1 shards\shard-2 shards\shard-3
# 校验
python validate_training_data.py validate-dataset --dir <full-dir>
node tools\training-trace-contract-check.mjs <full-dir>
```

- 每个分片目录本身也是合法的 v0.4 数据集（`validate-dataset` 可直接通过，`game_index` 不要求从 0 开始）；分片 manifest 的 `shard` 记录 `game_index_offset/games`。
- `tools/merge-training-shards.mjs`：校验各分片自身文件字节数/SHA-256、相同 `dataset_id/created_at/producer/rules/encoding/search/trace_contract`、局号连续且无缺口/重叠（必须覆盖 `0..N-1`）、splits 为空；按局号顺序**逐字节拼接** `games.jsonl`/`samples.jsonl`（与同参数单进程输出逐字节一致）；重建 `manifest.json` 的 `counts`（各分片求和）、`shards`（合并文件哈希/字节）、`splits` 为空、去除 `shard`、新增 `shard_composition[{game_index_offset,games,games_sha256,samples_sha256,manifest_sha256}]` 并在 `notes` 说明；写出 `SHA256SUMS.txt`。任一分片损坏/配置不一致/局号缺口都会非零退出并报错（不产出合并结果，除非全部校验通过）。
- CTest `training.shard_merge_smoke`（`training-shard-merge-smoke.mjs`）：用 2 局 × 8 sims 生成单进程对照与 2 个 offset 分片，合并后断言 `games.jsonl`/`samples.jsonl` 逐字节相等、`SHA256SUMS.txt` 正确、`shard_composition` 偏移/数量正确（实测通过；另以 4 分片 × 8 sims 手工验证同样逐字节一致，AI v0.4 validator PASS）。
- 注意：只有**同一生成器二进制、同一 `--seed`/`--dataset-id`/`--created-at`/搜索参数**的分片才能合并；分片合并与单进程运行都不写 `elapsed_ms`（`--emit-timing` 仅用于非可复现探索集，分片合并时会出现字节不可复现，不建议用于 A2 规范集）。

## 4. 构建/运行

```powershell
cd D:\Develop\github\Monte-Carlo\five
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\build.ps1 -Preset p4a-release -Test
# -> out\p4a\bin\five_train_gen.exe；CTest 12/12（含 training.train_gen_smoke、training.trace_contract_smoke、training.shard_merge_smoke 与 A3 纯测试 search.onnx_evaluator_contract）

# 复现数字字节级一致的 smoke（dataset_id/created-at 固定）：
.\out\p4a\bin\five_train_gen.exe --out D:\Develop\github\_team\artifacts\five\train-a1-smoke-20261227 ^
  --dataset-id five-freestyle-a1-smoke --games 2 --simulations 32 --seed 20261227 --created-at 2026-12-27T00:00:00Z

# 200 sims canonical smoke（1 局 40 手，约 17s，N150）：
.\out\p4a\bin\five_train_gen.exe --out D:\Develop\github\_team\artifacts\five\train-a1-canonical-200sims ^
  --dataset-id five-freestyle-a1-canonical --games 1 --simulations 200 --seed 20261227 --created-at 2026-12-27T00:00:00Z
```

`p4a-release` 预设：`FIVE_BUILD_P0_TOOLS=OFF`、`FIVE_BUILD_P1_CORE=ON`、`FIVE_BUILD_P2_SERVICE=OFF`、`FIVE_BUILD_TRAINING_TOOLS=ON`；构建产物在 `out/p4a`。普通 P0/P1/P2 预设不开启训练工具（`FIVE_BUILD_TRAINING_TOOLS` 默认 OFF），运行时目标与测试集合不增加训练代码。`training.trace_contract_smoke` 与 `training.shard_merge_smoke` 需要 Node（仅测试期，零 npm 依赖）；未找到 Node 时不注册这两项测试。

## 5. A1 smoke 实测（2026-12-27）

- `train-a1-smoke-20261227`（2 局、32 sims、78 个位置、seed 20261227、created_at 2026-12-27T00:00:00Z，`producer.git_commit=923d268`、`git_dirty=false`）：重复两次 `games.jsonl`/`samples.jsonl`/`manifest.json` **逐字节一致**（sha256 `c4493cebb4af775d…` / `8d7c69ceafa5fdc9…` / `735e35b265c342c0…`）；AI v0.4 validator `VALIDATE-DATASET: PASS {"games":2,"samples":78,"shards":2,"errors":0,"warnings":0}`；C++ contract checker PASS（2 局 78 步）。`games.jsonl`/`samples.jsonl` 字节与修正前一致（样本与对局内容不变），仅 `visits` 顺序及 manifest 变化。
- `train-a1-canonical-200sims`（1 局、200 sims、40 手、黑 0/白 1 胜）：首步 `root_visits` 200 项、sum=200=simulations，每步 `root_visits` 非空（1..200 项），`root_value` 合法，`trace_scope="full_root"`；`final_hash=01773bfbe4f11bc8`，`seed=6871908771813880000`；AI v0.4 validator `PASS`（0/0）；C++ contract checker PASS（40 步，其中 9 步 `visits` 顺序与 `root_visits` 不同，37 步有同 visits 的 tie-break 见证）；`games.jsonl` sha256 `2145405954559c02…`（116,770 B），`manifest.json` `b39895b0874e2e06…`（2,516 B），`samples.jsonl` sha256 `b04190dd438ca46c…`（227,715 B，未变）。
- 产物不进入 five 主仓，位于 `_team/artifacts/five/`（带 `SHA256SUMS.txt`/provenance README）；实现提交在本地分支 `feat/p4a-training`。

## 6. 与 AI/算法的对齐结论（v0.4 已冻结）

1. `moves[i].root_visits`：完整根 visits，严格按 `action_index` 升序、无重复、`count>=1`、sum=simulations（已实现并断言）。
2. `moves[i].visits`：保持 P2 候选语义（`visits` 降序、同值 `action_index` 升序、≤`max_candidates`）；`max_candidates=225` 时与 `root_visits` 同集合、不同排序（已实现并断言）。
3. `moves[i].trace_scope="full_root"` 为 AI v0.4 规范位置；记录顶层 `trace_scope` 仅作加法兼容保留（schema 允许），不参与校验/训练。
4. `manifest.trace_contract` 只输出 AI v0.4 的 7 个固定键（字段值见 §2；额外键虽被 schema 允许，但不再输出以免歧义）。
5. `elapsed_ms` 默认省略（字节可复现）；A2/A4 若需要计时统计，可用 `--emit-timing` 另存非可复现探索集或由 manifest 记录外部计时。
6. Python 直接调用 RuleSet/ClassicMctsEngine 的 pybind11 绑定留给 A4 需求评估（A1 用 headless 生成器已满足数据产出与确定性要求）；如需绑定，C++ 可另立可选目标，不影响本分支。
7. A2 分片：`--game-index-offset` + `merge-training-shards.mjs` 生成的合并数据集保持 v0.4 契约与单进程等价字节；1000 局规格（threads=1、200 sims、tactical、argmax、policy T=1.0、固定 seed/created-at）由 AI/Chief 在 A2 任务单中固定，本生成器不内置写死 1000 局。
