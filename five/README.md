# five（Monte-Carlo 五子棋 AI）

> 当前处于 P2：已交付 `five_core` 规则内核 + `five_search` 经典 MCTS 基线（ClassicMctsEngine，含战术 rollout/urgency）+ 线程安全应用服务/协议 v1（stdio + 本机 WS）+ legacy C API 适配器。旧 Qt/GDI UI 仅作 legacy 保留，不复活。详细文档：
> - P0 基线（legacy 现状、构建/冒烟/基准/旧行为对照）：[`docs/p0-baseline/README.md`](docs/p0-baseline/README.md)
> - P1 规则内核与接口契约：[`docs/p1-rule-core/README.md`](docs/p1-rule-core/README.md)、[`rules.md`](docs/p1-rule-core/rules.md)、[`api-and-versions.md`](docs/p1-rule-core/api-and-versions.md)、[`golden.md`](docs/p1-rule-core/golden.md)、[`legacy-and-migration.md`](docs/p1-rule-core/legacy-and-migration.md)
> - P2 服务/协议/经典 MCTS/适配器：[`docs/p2-service-protocol/README.md`](docs/p2-service-protocol/README.md)、[`protocol-v1.md`](docs/p2-service-protocol/protocol-v1.md)、[`search-and-difficulty.md`](docs/p2-service-protocol/search-and-difficulty.md)、[`benchmark-and-robustness.md`](docs/p2-service-protocol/benchmark-and-robustness.md)、[`legacy-adapter.md`](docs/p2-service-protocol/legacy-adapter.md)；canonical 协议资产 `protocol/`（schema v1 revision 1.0.1 + fixtures + Node 校验器）
> - P4A A1 训练数据生成器（可选离线工具，不进入运行时）：[`docs/p4a-training/README.md`](docs/p4a-training/README.md)；P3a stdio 网关保障：[`docs/p4a-training/stdio-gateway.md`](docs/p4a-training/stdio-gateway.md)
> - P4A A3 ONNX Runtime CPU 推理接入（可选外部 SDK/模型，不进入运行时）：[`docs/p4a-inference/README.md`](docs/p4a-inference/README.md)
> - 架构与决策记录：`D:\Develop\github\_team\reports\five-architecture-and-tech-plan.md` v1.1；架构页 `docs/architecture/`（历史）

## 快速开始（Windows，VS Build Tools）

需要：Visual Studio Build Tools（MSVC C++ 工作负载，自带 CMake/Ninja；或自行安装 CMake ≥ 3.20 + Ninja）。脚本会通过 vswhere 自动导入 MSVC 环境。

```powershell
cd D:\Develop\github\Monte-Carlo\five

# P2（推荐，Windows 硬门禁）：one-click build + 全部 CTest（P0/P1 回归 + 服务/协议/并发/WS/适配器/协议 schema）
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\build.ps1 -Preset p2-release -Test

# P1：one-click build + CTest（规则/属性/Golden/契约/编码/旧 API 冒烟）
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\build.ps1 -Preset p1-release -Test

# P1 完整本地门禁（含 CLI selfplay 1000 局与规则微基准 five.bench/1）
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\p1-gate.ps1

# P0 legacy 门禁（旧引擎基线；p0 预设不构建 P1 目标）
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\build.ps1 -Preset p0-release -Test

# P4A A1 离线训练数据生成器（可选，默认 OFF；仅 core/search，不构建 P2 服务）
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\build.ps1 -Preset p4a-release -Test
```

产物在 `out/p2/bin/`（或 `out/p1/bin/`、`out/p0/bin/`）；P2 新增：

- `five_server.exe --transport stdio|ws [--port N]`：协议 v1 服务（stdin/stdout NDJSON；本机 WS 打印 `FIVE_WS_LISTENING port=<N>`）。
- `five_p2_bench.exe`：ClassicMctsEngine 基准（`five.bench/1` JSON：固定模拟/时间预算、tactical vs uniform、线程 1/4、自对弈步数/延迟）。
- P1 工具（`five_core_cli.exe`、`five_core_bench.exe`）仍可用。

P1 工具：

- `five_core_cli.exe`：`version` / `rules list` / `rules describe <id>` / `rules validate --rule-id <id> --config-file cfg.json` / `selfplay --games N --seed S` / `encoding --moves 112,113`。
- `five_core_bench.exe --repeats 3 --seed 20261227 --out rules-bench.json`：规则微基准（`five.bench/1`）。
- 旧：`five_headless.exe`（legacy 冒烟 `smoke`/`move`）、`five_bench.exe`、`five_old_behavior_test.exe`。

CTest 稳定名称：`rules.units`、`rules.config`、`rules.golden_cases`、`rules.golden_encoding`、`rules.property_random`、`rules.contract_plugin`、`search.contract_mock`、`rules.cli_selfplay`、`legacy.five_api_smoke`（P2 预设下为适配器冒烟）、`p0.headless_smoke`、`p0.old_behavior`、`p2.classic_mcts`、`p2.service_protocol`、`p2.service_concurrency`、`p2.ws_e2e`（Windows）、`protocol.canonical_fixtures`、`protocol.server_session_schema`。

> 构建注意：zh-CN VS/CMake 下若手工调用 CMake/Ninja，请先把控制台切到 UTF-8（`chcp 65001`），否则 `rules.ninja` 中本地化 `/showIncludes` 前缀会被错误编码、导致改头文件不触发重编；`scripts/build.ps1` 已自动处理。P2 用 `-Preset p2-release`（`FIVE_BUILD_P2_SERVICE=ON`；P1/P0 预设关闭 P2）。P2 预设下 `five` SHARED 为 legacy 适配器，旧引擎只作 `five_legacy_old` 静态库供 P0 对照工具链接。

## 当前默认规则（`freestyle-gomoku` v1）

15×15、黑先、**恰好连五胜**、长连不判胜（`overline_win=false`，可配置）、活四/四子不判胜、满盘和棋、无禁手、无开局规则。`rule_id/rule_version/config_hash`、`hash_version=1`、`input_encoding_version=1` 进入 `RuleInfo/GameSpec/GameRecord`。旧引擎的活四判胜/满盘无和棋/31 秒 timeout/软上限只保留在 P0 对照与 legacy 库中，**不是目标行为**。

## 历史（P0）

旧 `five` 库（`include/five.h` + `src/`）与旧 Qt/QML、GDI 工程仍保留在仓库中；P2 预设下 `include/five.h` 由新适配器实现（见 `docs/p2-service-protocol/legacy-adapter.md`），旧 UI 不构建。所有旧行为证据在 `docs/p0-baseline/`（基准、冒烟、43 项旧行为对照）。
