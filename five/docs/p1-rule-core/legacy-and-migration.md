# legacy 路径与迁移 / 弃用说明（P1）

## 1. P1 现状

- **旧 `five` 共享库与 `include/five.h` 保持可构建、可用**：根 `CMakeLists.txt` 仍构建 `five`（`src/five.cpp` 原样未改，导出 `five_prepare/five_start_game/five_calc_next`）；`include/five.h`、`include/five_global.h` 未改签名/语义。
- 旧 Qt/GDI UI 不复活、不构建（Qt5/VS2017 工具链不可用；`.pro`/`.vcxproj`/`build/` 旧文件未动）。
- P0 旧行为对照测试保留在 `five_old_behavior_test`（CTest `p0.old_behavior`）；`five_headless`（`p0.headless_smoke`）仍是旧 API 冒烟。P1 新增 `legacy.five_api_smoke` 证明在 P1 配置下旧库仍能链接运行。
- **P1 未实现 legacy → 新内核的适配器**（按 E P2 计划在 P2 做）。当前旧 `five` 库与新 `five_core` 是**并行的两套实现**：旧库保留只用于兼容/对照，新代码（搜索/服务/UI/训练）必须用 `five_core`。P1 没有在新内核里复制旧规则，也没有把旧 bug 带进新规则。
- 方向（P2 目标）：`five_prepare/five_start_game/five_calc_next` 作为薄适配器转调新 `GameService`/`SearchEngine`（`ClassicMctsEngine`），不复制规则；旧行为（活四判胜、满盘无和棋、约 31 秒 timeout 语义、limit 软上限、占用覆盖）**不保留**（决策记录 8），旧 Qt/GDI 仅迁移期参考，之后冻结/退役。

## 2. 新旧对照

| 方面 | 旧 `five`（legacy，P0 冻结） | 新 `five_core`（P1） |
|---|---|---|
| 入口 | 全局 C API 3 函数；进程单例 | 值类型 + `RuleSet`/`RulePlugin`/`RuleRegistry`/`Game`；无全局状态 |
| 棋盘/规则 | 15×15 硬编码；规则散在 `board`/`five.cpp`；活四判胜、长连判胜、满盘无和棋 | `BoardGeometry` 参数化；`RuleConfig`；`freestyle-gomoku` 恰好连五、长连不判胜、活四不判胜、满盘和棋；规则只在规则层 |
| 落子占用 | `steps::set` 覆盖已占格并加计数 | `apply` 拒绝已占/越界（`illegal_move`）；终局后拒绝（`game_over`）；`move_count` 不变量 |
| 终局查询 | 不通过 API 暴露胜负；UI 不停止 | `terminal(pos)` 返回 Ongoing/Win/Draw + winner + reason；`legal_moves` 终局为空 |
| 哈希/undo | 无位置哈希、无 undo | Zobrist 64-bit `hash_version=1`；`Game` 历史栈 undo 还原 Position/hash |
| 搜索 | `five_calc_next` 阻塞 + 1 秒循环回调、软 limit、timeout 粘滞、多线程全局池 | P1 只冻结 `SearchConfig/SearchResult/SearchStats/IEvaluator/ISearchEngine/JobContext` 接口 + mock；真实经典 MCTS 在 P2 |
| 版本/身份 | 无版本 | `rule_id/rule_version/config_hash/hash_version/api_version/input_encoding_version`；`GameSpec/GameRecord` 记录 |
| 训练编码 | 无 | `encode_features_v1`（4×15×15，`input_encoding_version=1`）+ Golden |

## 3. 弃用（deprecated）计划与规则

1. **P1（当前）**：`include/five.h` 标记为 *legacy*（文档层面；头文件内容未改，以免破坏旧用户编译）。示例、新代码、测试指南全部指向 `five_core`。旧 UI 不新增功能。
2. **P2**：提供 legacy 适配器（旧 C API → 新服务/引擎），旧 C API 标 `deprecated`（编译/Source 级注释 + 文档），保留至少一个次版本兼容期；旧行为（31 秒/活四/软上限等）不承诺保留，按新语义工作并在迁移说明中列出差异；旧 UI 可经适配器/协议冒烟，随后冻结。
3. **P3/P5**：新 UI 稳定后按 B.4.4-11 流程移除旧 UI；legacy C API 兼容期结束再移除（若需要可保留一个仅依赖 legacy 库的 tag/分支供历史回放）。
4. 旧的 `p0.*` 测试与 `docs/p0-baseline/` 永远只作“P0 legacy 基线”；不得作为新规则/新搜索的回归期望。

## 4. 升级/迁移建议（给旧用户与后续 owner）

- 需要规则查询/落子合法性/终局/哈希：改用 `RuleRegistry::create_ruleset("freestyle-gomoku", 1, RuleConfig{})` 得到 `RuleSet`，用 `Position`/`Move`/`Game`；不要直接调用旧 `five_calc_next` 判断合法性。
- 需要搜索：P1 只有接口与 mock；P2 提供 `ClassicMctsEngine`（注册表、`SearchEngine::search`、硬预算/取消/seed）。旧 UI 若要提前接新内核，应等待 P2 legacy 适配器或协议，而不是在 UI 里重写规则/搜索。
- 旧对局/训练数据：旧引擎没有对局记录与版本字段，且规则口径不同（活四判胜等），**旧数据不得进入新训练集/新规则复现**（AI 文档附录同结论）。新记录用 `GameRecord` v1（`schema_version=1`）。

## 5. 构建说明

- P0 预设仍可单独构建旧库与 P0 工具（`scripts\build.ps1 -Preset p0-release -Test` → 2/2）；P1 预设额外构建 `five_core`/`five_search`/P1 CLI/测试（11 项 CTest 全绿，含旧库冒烟 `legacy.five_api_smoke`）。
- 旧库依赖 `Threads`；新 `five_core` 只用 C++17 标准库；二者无互相链接依赖（`five_search → five_core`；旧 `five` 独立）。新包不会把旧库带进核心/搜索依赖图。
