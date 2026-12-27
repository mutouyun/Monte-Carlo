# five（Monte-Carlo 五子棋 AI）

> 当前处于 P1：已交付新的 `five_core` 规则内核 + 搜索/评估器接口契约（mock）；旧 Qt/GDI UI 仅作 legacy 保留，不复活。详细文档：
> - P0 基线（legacy 现状、构建/冒烟/基准/旧行为对照）：[`docs/p0-baseline/README.md`](docs/p0-baseline/README.md)
> - P1 规则内核与接口契约：[`docs/p1-rule-core/README.md`](docs/p1-rule-core/README.md)、[`rules.md`](docs/p1-rule-core/rules.md)、[`api-and-versions.md`](docs/p1-rule-core/api-and-versions.md)、[`golden.md`](docs/p1-rule-core/golden.md)、[`legacy-and-migration.md`](docs/p1-rule-core/legacy-and-migration.md)
> - 架构与决策记录：`D:\Develop\github\_team\reports\five-architecture-and-tech-plan.md` v1.1；架构页 `docs/architecture/`（历史）

## 快速开始（Windows，VS Build Tools）

需要：Visual Studio Build Tools（MSVC C++ 工作负载，自带 CMake/Ninja；或自行安装 CMake ≥ 3.20 + Ninja）。脚本会通过 vswhere 自动导入 MSVC 环境。

```powershell
cd D:\Develop\github\Monte-Carlo\five

# P1（推荐）：one-click build + CTest（规则/属性/Golden/契约/编码/旧 API 冒烟）
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\build.ps1 -Preset p1-release -Test

# P1 完整本地门禁（含 CLI selfplay 1000 局与规则微基准 five.bench/1）
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\p1-gate.ps1

# P0 legacy 门禁（旧引擎基线；p0 预设不构建 P1 目标）
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\build.ps1 -Preset p0-release -Test
```

产物在 `out/p1/bin/`（或 `out/p0/bin/`）：

- `five_core_cli.exe`：`version` / `rules list` / `rules describe <id>` / `rules validate --rule-id <id> --config-file cfg.json` / `selfplay --games N --seed S` / `encoding --moves 112,113`。
- `five_core_bench.exe --repeats 3 --seed 20261227 --out rules-bench.json`：规则微基准（`five.bench/1`）。
- 旧：`five_headless.exe`（legacy 冒烟 `smoke`/`move`）、`five_bench.exe`、`five_old_behavior_test.exe`。

CTest 稳定名称：`rules.units`、`rules.config`、`rules.golden_cases`、`rules.golden_encoding`、`rules.property_random`、`rules.contract_plugin`、`search.contract_mock`、`rules.cli_selfplay`、`legacy.five_api_smoke`、`p0.headless_smoke`、`p0.old_behavior`。

> 构建注意：zh-CN VS/CMake 下若手工调用 CMake/Ninja，请先把控制台切到 UTF-8（`chcp 65001`），否则 `rules.ninja` 中本地化 `/showIncludes` 前缀会被错误编码、导致改头文件不触发重编；`scripts/build.ps1` 已自动处理。需要新增 P1 测试/工具时用 `-Preset p1-release`（`FIVE_BUILD_P1_CORE=ON`），P0 预设保持 P0 目标集合不变。

## 当前默认规则（`freestyle-gomoku` v1）

15×15、黑先、**恰好连五胜**、长连不判胜（`overline_win=false`，可配置）、活四/四子不判胜、满盘和棋、无禁手、无开局规则。`rule_id/rule_version/config_hash`、`hash_version=1`、`input_encoding_version=1` 进入 `RuleInfo/GameSpec/GameRecord`。旧引擎的活四判胜/满盘无和棋/31 秒 timeout/软上限只保留在 P0 对照与 legacy 库中，**不是目标行为**。

## 历史（P0）

旧 `five` 库（`include/five.h` + `src/`）与旧 Qt/QML、GDI 工程仍保留在仓库中并可构建旧库/Tools；旧 UI 不构建。所有旧行为证据在 `docs/p0-baseline/`（基准、冒烟、43 项旧行为对照）。
