# five P1 规则内核与基础层（five_core）

> 日期：2026-12-27
> 阶段：P1 · 规则内核与基础层重构（Stage 2）
> 分支：`feat/p1-rule-core`（从 P0 交付头 `41bc6ac` 切出；本地提交，未 push）
> 基线：P0 交付头 `41bc6ac`（本地标签 `p0-delivered-41bc6ac`）；base `35afccd`（标签 `p0-baseline-35afccd`）未改
> 本文与 `rules.md` / `api-and-versions.md` / `golden.md` / `legacy-and-migration.md` 一起构成 P1 交付文档；对齐记录见 `_team/reports/five-p1/alignment.md`。

## 1. 这阶段做了什么

新增独立于旧 UI 的 `five_core`（规则内核/基础层）与 `five_search`（搜索/评估器接口骨架 + P1 mock），全部为**新增头文件/源文件 + 新构建目标**；未改动 `src/five.cpp`、`src/board.h` 等旧引擎与旧 Qt/GDI 代码（`git diff 41bc6ac..HEAD -- src/five.cpp src/board.h include/five.h ...` 为空）。

核心结果：

- **默认 `freestyle-gomoku` v1**：15×15、黑先、**恰好连五胜**、**长连不判胜**（`overline_win=false`，可在 `RuleConfig` 中配置用于插件/实验）、活四/四子不判胜、满盘和棋、无禁手/无开局规则；`four_terminal` 不进入默认 `RuleConfig`/canonical JSON/config_hash（遗留字段保留、默认 false、为 true 时明确拒绝）。
- **值语义内核**：`BoardGeometry`（5..19 参数化）、`Move`、`Position`（紧凑固定存储 + Zobrist 64-bit 哈希 + 不可变读，`apply` 返回新 Position）；`Game` 提供历史/undo（undo 后 Position 与 hash 精确还原）。
- **规则插件化**：`RulePlugin`（元数据 + 能力 + 配置校验 + 工厂）+ `RuleRegistry`（显式注册/枚举/查找/未知错误），内置 `freestyle-gomoku v1`；测试用 `mock-gomoku v7` **只注册**即通过同一契约套件。
- **版本化契约**：`api_version` / `search_api_version` / `hash_version` / `rule_config schema_version` / `input_encoding_version` / `game_spec` / `game_record` 常量独立；`rule_id` + `rule_version` + `config_hash`（`sha256-cjson-v1:<hex>`，canonical JSON）进入 `RuleInfo`、`GameSpec`、`GameRecord`。
- **规范化序列化**：`RuleConfig` / `Position` / `GameSpec` / `GameRecord` JSON 往返（严格字段/哈希校验）；`GameRecord` 回放校验规则身份、着法合法性、终局结果与 `final_hash`。
- **编码 v1**：`encode_features_v1` 输出 4×15×15 float32（己方/对方/上一手/行棋方是否黑），与独立 Python 参考实现算出的 10 条 Golden SHA-256 逐位一致。
- **搜索/评估器接口冻结**：`SearchConfig`、`SearchResult`、`SearchStats`、`StopReason`、`SearchProgress`、`IProgressSink`、`JobContext`（取消/截止）、`IClock`、`IEvaluator`（唯一入口 `evaluate_batch`）、`EvaluatorCapabilities`、`ISearchEngine`、`EngineCapabilities`、`SearchDependencies`；提供 `UniformEvaluator` 与 `MockSearchEngine`（P1 契约测试替身，不是棋力实现；PUCT/NN 仍不做）。
- **工具**：`five_core_cli`（rules list/describe/validate、selfplay、encoding）、`five_core_bench`（five.bench/1 规则微基准）、`scripts/p1-gate.ps1`（一键本地门禁）。
- **测试**：7 个新测试可执行文件、9 个新 CTest 用例 + P0 的 2 个 legacy 用例（共 11 个，全部通过）；`p0.*` 旧行为测试与 P1 新规则测试隔离。

## 2. 一键构建与 CTest

```powershell
cd D:\Develop\github\Monte-Carlo\five

# P1：核心 + P1 工具/测试 + P0 工具/测试（Release，out/p1）
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\build.ps1 -Preset p1-release -Test

# 一键 P1 本地门禁（构建+ctest+CLI 自对弈 1000 局+规则微基准，输出到 out/p1/results/）
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\p1-gate.ps1

# 仅重新跑测试
$ctest = 'C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\ctest.exe'
& $ctest --test-dir out\p1 --output-on-failure
```

- 预设：`p1-release`（`out/p1`）、`p1-debug`（`out/p1-debug`）。P0 预设 `p0-release`/`p0-debug` 仍只构建 P0 目标（`FIVE_BUILD_P1_CORE=OFF`），P0 门禁保持原样（重新验证 2/2 通过）。
- **构建环境修复**：zh-CN VS/CMake 下 `/showIncludes` 前缀在 `rules.ninja` 被错误编码，导致 Ninja 头文件依赖跟踪静默失效（改头文件不重编）。`scripts/build.ps1` 在调用 CMake 前 `chcp 65001` 切 UTF-8 控制台代码页，已验证 `msvc_deps_prefix = 注意: 包含文件:` 正确且改头文件会触发重编。若手工调用 CMake（不经脚本）建议先 `chcp 65001`；干净构建不受影响。

### 2.1 CTest 稳定名称（QA 门禁筛选）

| CTest 名称 | 可执行文件 | 内容 | 本次检查数 |
|---|---|---|---:|
| `rules.units` | `five_core_rules_test` | 几何、Position/hash/JSON、合法着法、恰好五连/活四/长连、满盘和棋、undo | 69 |
| `rules.config` | `five_core_config_test` | RuleConfig canonical/hash/解析、注册表/插件元数据、错误码、GameSpec/GameRecord 往返与回放 | 66 |
| `rules.golden_cases` | `five_core_golden_test` | 11 条规则 Golden 局面（状态/胜者/原因/哈希）| 122 |
| `rules.golden_encoding` | `five_encoding_test` | encoding v1 结构与 10 条 Golden SHA-256 | 81 |
| `rules.property_random` | `five_core_property_test` | 固定种子随机对局：1000 局默认 + 100 局 overline_win=true、undo/hash 还原、可复现 | 6（内部 1100 局、逐手不变量） |
| `rules.contract_plugin` | `five_core_contract_test` | builtin + mock RulePlugin 共用契约套件、只注册接入 | 69 |
| `search.contract_mock` | `five_search_contract_test` | UniformEvaluator + MockSearchEngine + SearchConfig 校验（EVAL/SRCH P1 子集） | 57 |
| `rules.cli_selfplay` | `five_core_cli selfplay --games 20 --seed 20261227` | CLI 自对弈冒烟 | — |
| `legacy.five_api_smoke` | `five_headless smoke --timeout 0 --moves 1` | 旧 `five.h` / `five.dll` 路径仍可构建运行 | — |
| `p0.headless_smoke`、`p0.old_behavior` | P0 工具 | 旧行为对照（**仅 legacy 对照，不是新规则门禁**） | 39/43 |

筛选示例：`ctest --test-dir out\p1 -R rules`、`-R property`、`-R golden`、`-R contract`、`-R legacy`。完整结果见 `results/ctest.txt`。

## 3. 文件地图

```
five/
  include/five/version.hpp                 P1 版本常量（api/search/hash/config schema/encoding/record）
  include/five/core/
    result.hpp  span.hpp  rule_error.hpp   Result<T,E> / Span / 稳定错误码
    geometry.hpp                           BoardGeometry（index = y*size+x）
    position.hpp                           Move / Stone / Player / Position（值语义、Zobrist、JSON）
    sha256.hpp  rule_config.hpp            SHA-256；RuleConfig（canonical JSON + config_hash + from_json）
    ruleset.hpp                            RuleSet / RuleInfo / TerminalState / GameStatus
    rule_plugin.hpp                        RulePlugin / RulePluginInfo / RuleCapabilities / RuleRegistry
    encoding.hpp                           input_encoding_version=1 特征编码
    game.hpp                               Game（历史栈、apply/undo）
    game_record.hpp                        GameSpec / GameResult / GameRecord / replay_game_record
  include/five/search/
    job_context.hpp                        IClock / SystemClock / JobContext / NullJobContext
    search_config.hpp                      SearchConfig / SearchError / validate_search_config
    search_result.hpp                      StopReason / MoveStat / SearchStats / SearchResult / SearchProgress / IProgressSink
    evaluator.hpp                          EvalRequest / EvalItem / EvaluatorCapabilities / EvalError / IEvaluator
    search_engine.hpp                      EngineCapabilities / SearchDependencies / ISearchEngine
    mocks.hpp                              UniformEvaluator / MockSearchEngine（P1 契约测试替身）
  src/core/*.cpp + json.hpp                实现（内部最小 JSON 解析/写出，无第三方依赖）
  src/search/search_config.cpp, mocks.cpp  搜索配置校验 + P1 mocks
  tools/five_core_cli.cpp                  rules CLI / selfplay / encoding
  tools/five_core_bench.cpp                five.bench/1 规则微基准
  tests/core_*_test.cpp, encoding_test.cpp, search_contract_test.cpp
  tests/golden_vectors.hpp                 Golden 规则局面 / Zobrist 哈希 / 编码向量
  tests/support/                           test harness、mock rules、共享规则契约套件
```

## 4. 验证证据（本机实跑）

环境：Windows 11（NT `10.0.26300`）x64，Intel N150（4 逻辑核），11.75 GB RAM，MSVC `19.50.35724`（`_MSC_VER 1950`），CMake `4.1.2-msvc8`，Ninja `1.12.1`，Release（`/W3 /utf-8`）。旧 `async.h` 的 C4858 是旧代码既有告警；P1 新代码在 `/W3` 与 `-Wall -Wextra` 下无新告警（Windows 实测；Linux 未实测，见 §7）。

```
# 干净构建（删除 out/p1 后）
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\build.ps1 -Preset p1-release -Test
→ 100% tests passed, 0 tests failed out of 11   (Total Test time 21.45 s)

# 旧 P0 预设回归
powershell ... scripts\build.ps1 -Preset p0-release -Test
→ 2/2 passed (p0.headless_smoke 4.09s, p0.old_behavior 6.12s)

# CLI 自对弈 1000 局（固定种子）
out\p1\bin\five_core_cli.exe selfplay --games 1000 --seed 20261227 --json out\p1\results\selfplay.json
→ selfplay rule_id=freestyle-gomoku rule_version=1 config_hash=sha256-cjson-v1:cea0901168d5b27f10f501bb4391df663dd27224f473978bea52eb4d632d110e
  seed=20261227 games=1000 black_wins=513 white_wins=487 draws=0 total_plies=112015 min_plies=37 max_plies=208 avg_plies=112.015 illegal=0
  SELFPLAY PASS
```

归档于 `results/`：`ctest.txt`（11/11）、`selfplay.txt/json`（另有 `selfplay-run2.json`）、`rules-bench.json/txt`（首轮）与 `rules-bench-run2.json/txt`（第二轮）、`golden-v1.json`。测试摘要（逐项输出会打印每条断言）：

```
five_core_rules_test: PASS (69 checks, 0 failures)
five_core_config_test: PASS (66 checks, 0 failures)
five_core_golden_test: PASS (122 checks, 0 failures)
five_encoding_test: PASS (81 checks, 0 failures)
five_core_property_test: PASS (6 checks, 0 failures)   # 1000 + 100 局，全部逐手不变量通过
five_core_contract_test: PASS (69 checks, 0 failures)
five_search_contract_test: PASS (57 checks, 0 failures)
```

### 4.1 规则微基准（`five.bench/1`，P1 首版基线）

命令：`out\p1\bin\five_core_bench.exe --repeats 3 --seed 20261227 --out out\p1\results\rules-bench.json`

元数据（见 `results/rules-bench.json`）：代码提交 `e8e519a833800696ce2ef4c909f1ea85a16adbdc`（short `e8e519a`，分支 `feat/p1-rule-core`，`dirty=false`；后续仅文档提交不改变代码）、`preset=p1-release`、`compiler=MSVC 19.50.35724.0`、`cmake=4.1.2-msvc8`、`ninja=1.12.1`、`host=DESKTOP-IAQSRK4`、`os=Windows 10.0.26300 x64`、`cpu=Intel(R) N150`、`logical_cores=4`、`memory_gb=11.75`。生成时间 UTC `2026-12-27T10:00:33Z`。单线程、固定种子、共享 4 核机器（其他 Bot 可能并行，故时间类指标为 W/recorded）。

| 用例 | workload | 每次迭代/游戏 | 中位耗时 | 中位吞吐 | 吞吐 min..max（离散度） |
|---|---|---:|---:|---:|---:|
| `legal_moves_generation` | 固定 6 子中盘局面 `legal_moves()` | 100,000 次 | 857.2 ms | **116,660 次/s** | 106,025..139,489（0.287） |
| `position_hash_recompute` | `compute_position_hash()` 全量重算（Zobrist 64-bit） | 1,000,000 次 | 1151.8 ms | **868,223 次/s** | 727,803..869,593（0.163） |
| `position_copy` | `Position` 值拷贝（含读取 hash） | 2,000,000 次 | 60.76 ms | **32.9M 次/s** | 30.1M..33.8M（0.113） |
| `random_playout` | 随机合法着法整局（`Game`/`RuleSet`） | 300 局/次 | 1656.3 ms | **181.1 局/s**；20,123 plies/s | 174.6..183.8 局/s（0.051）；19,691..21,384 plies/s（0.084） |

**同一代码的第二轮**（`scripts/p1-gate.ps1` 在 P1 HEAD `344d341` 上运行，机器较空闲；`results/rules-bench-run2.json/txt`，`dirty=false`，UTC `2026-12-27T10:06:19Z`）：legal_moves **443,773 次/s**（225.3ms/10 万次，离散度 0.109）；hash **3,071,864 次/s**（325.5ms/百万次，0.021）；copy **133.0M 次/s**（15.0ms/200 万次，0.400）；random_playout **224.4 局/s / 25,300 plies/s**（1337ms/300 局，离散度 0.399/0.084）。CLI 自对弈 1000 局（种子 20261227）结果与首轮完全一致（513/487/0，112015 plies，illegal=0）。

说明：

- 本轮没有可与 P0 直接横比的规则微基准——P0 `five_bench` 测的是旧 MCTS rollout（多线程、树/节点池、旧规则口径）。P1 规则层首版基线按 QA `baseline-archive-format.md` 的 `five.bench/1` 留档；P2 经典 MCTS 基准再与 P0 同机对照。
- 时间类指标受共享机器负载影响（另一次探针在更空闲时 legal_moves 约 383k/s、hash 约 2.6M/s、copy 约 90M/s、playout 约 505 局/s，说明波动可达数倍）；确定性计数（着法序列、hash、Golden）才是 G 级门禁。

## 5. 规则口径（摘要，详见 `rules.md`）

| 项 | P1 默认 `freestyle-gomoku` v1 |
|---|---|
| 棋盘 / 先手 | 15×15，黑先 |
| 胜利 | **恰好连五**（连续 5 子）；`overline_win=false` 时长连（≥6）**不判胜** |
| 活四/四子 | **不判终局**（修复旧 `over()` 活四判胜 bug）；`four_terminal` 仅遗留字段、默认 false、true 被拒绝、不入 canonical 配置/hash |
| 满盘 | 无五连 → `Draw / DrawFullBoard`（无胜者） |
| 禁手 / 开局 | `none`（保留配置字段/能力声明，后续规则插件） |
| 落子 | 只能落在空点；非法/重复/越界返回 `illegal_move`；终局后返回 `game_over`；盘面几何不匹配返回 `invalid_position` |
| 合法着法 | 按 action index 升序，终局返回空列表 |
| 哈希 | Zobrist 64-bit `hash_version=1`，覆盖盘面 + 行棋方 + last_move + 棋盘尺寸；增量与全量一致 |
| 版本 | `rule_id=freestyle-gomoku`，`rule_version=1`，`config_hash` 默认 `sha256-cjson-v1:cea0901168d5b27f10f501bb4391df663dd27224f473978bea52eb4d632d110e` |

## 6. 已知边界与风险

1. **Linux 未实测**：本机无 WSL/Docker/GCC 环境，Linux 构建/单测（P1-07）本轮**环境受限未验证**。代码只用 C++17 标准库与条件编译的进程信息查询；`src/core`/`src/search` 无 Windows-only 头文件（`tools/five_core_bench.cpp` 的 host 信息在非 Windows 有 fallback）。建议 P2 的 CI/sanitizer job 在 Linux 上验证（ASAN/UBSAN/TSAN 亦未实测）。
2. **`five_search` 仅为接口 + mock**：`MockSearchEngine` 不做真实树搜索（返回合法最小索引 + 合成 visits），只用于接口/契约验证；`ClassicMctsEngine`（P2）、引擎注册表（P2）、`PuctMctsEngine`/`OnnxNNEvaluator`/`ModelRegistry`（P4）未实现。`SearchDependencies` 暂不含线程池注入（P1 无引擎实现；P2 以新增可选字段/自建有界线程并 join 的方式补齐，属向后兼容的接口扩展）。
3. **`SearchConfig` 暂无 JSON 编解码**：P1 只冻结结构、字段语义与 `validate_search_config`；版本化 schema/协议序列化归 P2。`engine_options` 的键由引擎 capability 校验；mock 拒绝任何选项。
4. **GameRecord 是 P1 子集**：`moves` 为 `[{"move": idx}, ...]`（预留向后兼容追加每步 visits/search trace）；`dataset_id`/`game_index`/`seed`/identity/result/final_hash 已定；训练数据 manifest/samples 由 AI 在 P4A A1 冻结。`from_json` 对 GameRecord/GameSpec 忽略未知顶层字段以支持未来 minor 扩展，RuleConfig 则严格拒绝未知字段。
5. **编码 v1 固定 15×15**：其它棋盘尺寸返回 `invalid_position`；未来可变棋盘需升 `input_encoding_version`（ENCODERS 不变式）。Python 侧参考编码器由 AI 在 P1 后提供（本仓库已用独立 Python 脚本核对本文件引用的向量，脚本未入库）。
6. **旧引擎缺陷仍在**：`five`（legacy）库与 `p0.*` 旧行为测试保持原样（活四判胜、无和棋、约 31 秒 timeout、limit 软上限、占用覆盖）；这些仅作 P0 对照，不进入 `five_core`。旧 Qt/GDI UI 未复活。
7. **线程/内存健壮性（Sanitizer）未跑**：P1 允许记录（P1-09）；P2 转硬。
8. **`GameRecord::from_json` 对未知字段容错**，不会报告未来新增字段；这是版本兼容策略的有意取舍（RuleConfig 仍严格）。
9. **构建依赖本机 VS Build Tools**（cwd 下的 `scripts/build.ps1`）；普通 shell 无 `cmake`/`ctest` PATH（脚本会自动导入 VS 环境）。CI 草案尚未落入仓库（需 Chief 同意）。

## 7. 下一步（交接 P2）

- P2：`ClassicMctsEngine` 实现并注册（`engine_id` 注册表）；`SearchConfig`/`SearchResult` 硬预算语义（时间/模拟/最大深度上限/线程）与真实取消/截止/进度；`GameService`/会话/协议 v1（frontend/对齐文档中的 Q1–Q10 决定已给）；legacy `five.h` 适配器转调新服务/引擎（不复制规则）；Linux + sanitizer 门禁；`five_core_bench` 增加更多规则/情形基准。
- 规则插件后续：`renju`（禁手判负）、`swap2` 等开局、可变棋盘/胜利长度由各自 `RulePlugin` 实现并复用 `tests/support/rule_contract_suite.hpp` 契约套件（新增规则只注册不改调用方）。

## 8. 提交与交付

- P1 分支 `feat/p1-rule-core`；base `41bc6ac`（P0 交付头，标签 `p0-delivered-41bc6ac`）。
- P1 代码提交：`cf54cbf`（P1 预设 + 构建依赖修复）、`e8e519a`（five_core 规则内核 + 搜索契约 + CLI + 测试；48 文件，含全部新增头/源/测试/工具）。
- P0 小修提交：`008687b`（README smoke 摘录补齐字段 + 记录 P0 交付 label；属 QA F1/F2）。
- 文档/归档提交：见 `git log --oneline`（本目录 docs 与 results 的提交在 `e8e519a` 之后，仅文档/结果）。
- 未 push、未改 remote、未重写历史；未安装/引入任何第三方依赖（JSON/SHA-256/测试 harness 均自实现）。
