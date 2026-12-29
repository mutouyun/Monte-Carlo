# five · P3 设计评审包 v0.2（协议 v1 对齐版）

> 状态：**待用户评审 / 拍板，不是定稿** · 日期：2026-12-27
> 基线：五子棋 P2 交付头 `09e1e1a`（`feat/p2-service-protocol`）；协议 v1 canonical schema **revision 1.0.1**，sha256 `805bc128b01c96f62f368f4dac92c69e4cd895eeb7b363ef289b60c343fca634`（74,437 B，`$defs=76`，顶层 `anyOf` 31 变体）；前端消费端需求 **v0.4**（`_team/reports/five-p2-frontend/`）
> 上一版：`docs/design/five-ui-direction-v0.1.md` + 三方向 HTML 原型 + 截图（视觉方向与令牌 v0.1 仍有效，本版不改视觉方向）
> 依据：架构方案 v1.1 决策记录 Q1–Q10（尤其 Q1/Q2/Q4/Q6/Q7/Q8/Q10）、`protocol-v1.md`、`search-and-difficulty.md`、前端消费端 v0.4、前端环境预研 `_team/reports/five-frontend-prefeasibility/01-environment-and-shell-feasibility.md`
> 性质：设计评审包（文档 + 看板 + 状态机图 + 复用原型）。**不改 five 实现、协议、规则；不安装依赖；不读/打印密钥；不 push。**

修订记录：

| 版本 | 日期 | 内容 |
|---|---|---|
| v0.1 | 2026-12-27 | 三方向视觉/交互方向、令牌、状态矩阵、开放项 O1–O13 |
| **v0.2** | 2026-12-27 | 以冻结协议 v1（schema 1.0.1）与前端消费端 v0.4 对齐：待拍板清单前置（O1–O16）、I1–I10 覆盖核对、G3 悔棋/取消/超时/提示/复盘/错误/重连状态与文案、v0.1 原型修正清单、P3a/P3b 范围与依赖、3D 可选成本/收益/触发条件 |

---

## 0. 待用户拍板清单（先看这里）

> 每条都给**推荐默认**与影响；编号延续 v0.1（O1–O13），新增 O14–O16。完整依据见 §2–§5。看板版：[`mockups/p3-review-board-v0.2.html`](./mockups/p3-review-board-v0.2.html)。

### 0.1 阻塞 P3 开工 / 需要现在决定

| 编号 | 问题 | 推荐默认 | 影响 |
|---|---|---|---|
| **O1** | 视觉方向选哪套？ | **A 墨韵 Kaya**（B 澄明 Studio、C 玄夜 Instrument 为备选；理由与原型见 v0.1 §3） | 决定令牌 v1.0、字体、组件与 3D 材质方向；不选就无法冻结视觉实现 |
| **O15** | P3 范围与资源：是否批准先做 P3a？是否批准安装 Rust 做 Tauri 壳？ | 批准 **P3a Web 2D 主链路先行**（Chrome + 本机 WS，或 Node/stdio 开发脚本即可立即开工，不依赖 Rust）；同时批准在 D: 安装 Rust 做 Tauri 壳验证，失败切 Electron | 涉及环境安装（C: 仅约 13.4 GB，Rust/缓存建议放 D:）与排期；不批准 Rust 只会推迟桌面壳，不阻塞 Web 前端 |
| **O14** | P3 的复盘是否包含实时分析（胜率/重新分析）？ | **不包含**：P2 的 `analyze` 仍是 `unsupported`、当前引擎为经典 MCTS；P3 复盘只展示 `get_record` 的**录制数据**（棋谱/回放/AI 着法候选 trace/`search_stats`），实时分析留 P4 | 决定复盘面板范围；避免把 v0.1 的“胜率 71% / 重新分析”示意误当 P3 交付 |
| **O11** | 启动行为 | **hello 后自动 `new_game`**：首次用 `hello.default_game`，之后用本地记忆且通过 hello 校验的配置，失败回退默认；不做“恢复上局” | 首屏无需二次点击；需处理 `hello → new_game → state` 的等待与失败重试 |
| **O6** | 悔棋入口（服务端 G3 语义已定）：思考中是否允许悔棋？终局是否提供“悔棋继续”？ | **A：思考中允许**（服务端先 `superseded` 取消搜索再撤销人类最近一手，`applied_plies=1`；按钮写明“取消思考并悔棋”）；结果卡提供次要入口“悔棋继续”。**简化备选 B**：P3a 思考中禁用（先取消再悔棋两步），P3b 升 A | 交互复杂度与测试；**不改协议**。v0.1 “思考中禁用”与 G3 的差异见 §3.3 |
| **O8** | 字体：内置还是系统回退？ | P3a 先系统回退（本机有 Noto Serif/Sans SC，目标机不保证）；若选 A 并要稳定观感，**P3b 内置标题衬线 Noto Serif SC 的 OFL 子集**（粗估 +1–4 MB，待实测），正文用系统微软雅黑；B/C 可全系统字体 | 观感一致性与包体/许可；不阻塞 P3a 功能 |
| **O12** | 窗口标题栏 | **系统原生标题栏**（Tauri 默认）；v0.1 原型里的 – □ × 只是视觉示意，前端顶栏只保留应用导航 | 壳/前端工作量与可访问性；减少无边框窗口拖拽/按钮实现风险 |

### 0.2 全量清单（含可在 P3 进行中决定项）

| 编号 | 问题 | 选项 | 推荐默认 | 影响 / 何时定 |
|---|---|---|---|---|
| O1 | 视觉方向 | A / B / C / 基于某套调整 | **A**（B 的数据布局、C 的分析读数氛围仅作组件参考，不混主题） | P3 开工前 |
| O2 | 默认主题 | 跟随系统 + 浅色回退 / 仅浅色 / 仅深色 | 跟随系统、浅色回退；深色「夜弈」为 A 令牌派生，P3b/P3c 可选 | 多做一套主题令牌与验收；P3 中段定 |
| O3 | 音效 | 默认开 / 关 / 仅落子声 | 默认开（首次手势后生效，可关）；落子/终局/提示基础音效，不做思考音与 BGM；可延后 P3c | 不影响核心；需合成或短采样；P3c 前定 |
| O4 | AI 思考信息级别 | 简洁 / 标准 / 详细 | **标准**：状态 + 用时 + 模拟 + 实际深度 + nps + 候选条（字段存在才显示，能力决定是否可显）；详细（节点/线程/seed/Q/stop_reason/effective_search）放折叠区；**不把 Q 标成胜率** | 思考卡布局与字段映射；P3a 前 |
| O5 | 取消/超时后的 UX（协议已定，请确认呈现） | 取消后暂停等“继续” / 取消后自动重试 | **取消后暂停在 `ai_turn`，不自动重试**：显示“AI 思考已取消” + [让 AI 继续走] [悔棋]；预算耗尽按 `completed` 正常落子且不报错；`outcome=error` 暂停 + 重试 | 决定自动 `request_ai` 逻辑；P3a 前确认 |
| O6 | 悔棋入口 | A 思考中允许（取消+撤回）/ B 思考中禁用先取消再悔 | **A**（见 §3.3）；P3a 求最小可先 B | P3b 前（P3a 可选 B） |
| O7 | 对局中手数显示 | 仅复盘 / 总是 / 设置可选 | 仅复盘显示手数；对局中始终保留末手标记 | 信息密度；无阻塞 |
| O8 | 字体 | 内置子集 / 系统回退 | 见 §0.1：P3a 系统回退，P3b 视 O1 决定内置标题衬线 OFL 子集 | 观感/包体/许可；P3a 前定方向、P3b 落地 |
| O9 | 语言 | 简体中文 / 中英双语 / 中文优先 i18n-ready | 中文优先；所有文案外置；已知服务端 `code`/`difficulty_id`/`reason` 做本地化映射，未知回退服务端 `message`/`display_name`；不正式发布英文 | 字符串与错误映射；P3a 前 |
| O10 | 复盘数据范围 | 仅当前会话 / 当前会话 + 缓存上一局 / 多局持久化 | P3a 当前会话 `get_record`；P3b 在切新局前抓取并缓存 `GameRecord` 支持“上一局复盘”，可选导出 JSON；不做多局历史库与服务端持久化 | `new_game` 后旧会话不可访问；P3b 前 |
| O11 | 启动行为 | 自动 new_game / 欢迎面板 / 恢复上局 | **自动 new_game**（见 §0.1）；不恢复上局 | P3a 前 |
| O12 | 标题栏 | 系统原生 / 自绘 | 系统原生（见 §0.1） | 壳前 |
| O13 | 3D 立项时机 | P3 后 spike / 提前 / 不做 | **P3 不做**；P3 验收后 1–2 天技术 spike 再决定（§5） | P3 后 |
| O14 | 复盘实时分析 | P3 不做 / P3 先做占位 | **P3 不做**（见 §0.1） | P3 开工前 |
| O15 | P3 范围与资源 | 批准 P3a/Tauri 或等 P4 | 批准 **P3a 先行** + 批准 Rust 安装（Tauri），失败切 Electron | 立即 |
| O16 | 本地双人 / 其他 | P3 不做 / P3b 可选本地双人 | P3a 不要求；P3b 可选本地双人（`players` 双 `human` 协议已支持）；AI-vs-AI、观战、在线不做 | 少量入口/测试；P3b 可选 |

> O5/O6 的协议侧已由 Chief 裁定并落地（G3、D-02、D-10）；本表只请用户确认 **UI 呈现与入口**，不需要改协议。O14 是 v0.2 新识别出的范围澄清。

---

## 1. 三个视觉方向汇总与推荐（沿用 v0.1，不改视觉）

| 方向 | 定位 | 主截图 | 结论 |
|---|---|---|---|
| **A 墨韵 Kaya（推荐）** | 暖木棋盘 + 宣纸底 + 朱砂印章强调；宋体标题、等宽数字；长时段舒适、3D 材质延展最自然 | [`a-thinking.png`](./screenshots/a-thinking.png) | **推荐**：文化亲和、黑白子对比稳定、Canvas 2D 已程序化验证 |
| B 澄明 Studio | 白工作室 + 冷灰 + 钴蓝单一强调色；紧凑数据面板、工具感 | [`b-studio-thinking.png`](./screenshots/b-studio-thinking.png) | 备选：更现代/工具化，品牌个性较弱 |
| C 玄夜 Instrument | 墨蓝深色 + 青色数据 + 黄铜胜利色；分析仪表感 | [`c-instrument-thinking.png`](./screenshots/c-instrument-thinking.png) | 备选：分析氛围最强；作为默认深色有黑子可读性/疲劳风险 |

- 三方向原型仍可直接评审：`mockups/direction-a-ink.html`、`direction-b-studio.html`、`direction-c-instrument.html`（各含 6 场景，底部场景条；`?scene=…&clean=1`）。
- **视觉结论不变**：推荐 A；若用户选 B/C，v0.1 的布局骨架、状态模型、令牌结构与本版状态/文案规范全部复用。
- **v0.2 只做协议对齐与范围修订**：v0.1 原型里的示意数据与部分控件已与冻结协议不一致（见 §2.4 修正清单），**P3 实现以 v0.2 文档为准；v0.1 HTML 仅用于观感/布局评审，不是实现规格**。

---

## 2. 与冻结协议 v1（schema revision 1.0.1）对齐

### 2.1 基线事实（本次核对，只读）

| 项 | 事实 | 来源 |
|---|---|---|
| 协议版本/握手 | `hello.protocol_version="1.0"`；客户端主版本必须为 1；同主版本（如 1.9）服务端回 1.0；主版本不符返回 `unsupported`（`details.supported_versions=["1.0"]`）；`hello` 必须是第一条命令，重发幂等并复用当前会话 | `protocol-v1.md`、schema 1.0.1 |
| schema | revision 1.0.1，74,437 B，sha256 `805bc128b01c96f62f368f4dac92c69e4cd895eeb7b363ef289b60c343fca634`，`$defs=76`，顶层 `anyOf` 31 | 本次 `Get-FileHash` + 前端快照比对一致 |
| 实际 `hello.capabilities`（live） | `thinking_candidates, search_stats, legal_moves, winning_cells, undo, hint, record` | 前端 live 记录 `_team/reports/five-p2-frontend/results/live-A-with-schema-raw.ndjson` |
| 实际难度（live） | `easy` / `medium` / `hard`（`display_name` 为 Easy/Medium/Hard）；high/master 未提供（P4） | 同上；`search-and-difficulty.md` |
| 实际引擎（live） | `classic-mcts` v1.0.0；`depth_semantics=upper_bound`；`uses_evaluator=false`；`option_schema` 含 `rollout_policy`、`rollout_depth`；`threads_supported=true`、`supports_cancel/deadline/progress=true` | 同上；`search-and-difficulty.md` |
| 实际上限（live） | `time_ms` 1–60000（默认 1000）、`max_simulations` 1–5,000,000、`max_depth` 1–64、`threads` 1–逻辑核数（本机 4）、`max_candidates` 1–225；越界 `out_of_range`（`details.field`），不钳制 | 前端 v0.4 §3 G4；本次 schema 断言 |
| 模型（live） | `nn-preview`（不可用，`model_not_found`）、`uniform-v1`（可用）；模型列表与可用性来自 hello；classic 不消费 evaluator，请求模型会回退并上报 `fallback_reason` | 前端 live 记录 |
| `feature_flags`（live） | `{}`；`analyze` 在 P2 为 `unsupported`（仅保留能力位；`feature_flags.analysis` 未启用） | live 记录；`protocol-v1.md` |
| 状态机阶段 | `phase ∈ waiting / human_turn / ai_turn / ai_thinking / game_over`；`state_version` 只在新快照时 +1（new_game=1、AI 搜索开始、AI 落子、取消 AI、make_move、undo、players 变化） | schema `StateSnapshot.phase`；`protocol-v1.md` |
| 显式 AI | **默认显式 `request_ai` + `ai_turn`**（不做自动 AI 服务端行为）；`make_move` 后只进入 `ai_turn`；`request_ai` 才进入 `ai_thinking` | D-02/D-14；实现 `game_service.cpp` |
| 搜索 | 搜索事件带 `purpose ∈ ai_move|hint|analyze` 与 `request_id`；`thinking` 不产生 state、不改 `state_version`；`hint` 不落子、不发 state；`search_finished` 必填 `request_id,purpose,state_version,outcome,best,candidates,stats` | schema；`protocol-v1.md` |
| 取消 AI | `cancel` → resp `{cancelled}` →（匹配）`search_finished(cancelled, cancel_cause=user)` → 若为 `ai_move`：`state(ai_turn)`，**不落子**，`state_version+1` | `protocol-v1.md`；前端 live G3/D-10 |
| 预算耗尽 | `outcome=completed`，正常 `move_made`；`stop_reason ∈ terminal/max_simulations/time_limit/max_depth/deadline`；`time_limit` 为软上限、`max_simulations` 为硬预算（不超调） | D-10；`search-and-difficulty.md` |
| AI 搜索错误 | 实现路径：`search_finished(outcome=error, error{code,message,retryable,request_id,state_version})`；若 `purpose=ai_move` 再 `state(ai_turn)`（`state_version+1`，不落子）。`protocol-v1.md` 未单列该事件顺序；P3 UI 同时容忍“未补发 state”的变体：收到 error 后若 phase 不明，调用 `get_state` 对账 | 源码 `src/service/game_service.cpp:1534-1545`（本次只读核对）；P3 开工时请 C++/前端再确认一次 |
| undo（G3） | 省略 `plies`：撤销人类最近一手及其后全部着法（AI 已回应通常 2 手；未回应/双人 1 手）；无人类着法 → `invalid_request` + `details.reason="no_human_move"`；终局可悔；活动搜索先取消（`superseded`，事件在响应前）；响应 `{applied_plies,state_version,state}`（`state` 必填），随后同版本 `state` 事件 | schema `UndoData`；`protocol-v1.md`；前端 live G3 |
| `GameResult` | `{state_version,winner(black|white|draw),reason(string),draw_reason?,winning_cells?[],foul?{player,move,reason_code,reason_text?},reason_text?}`；`state.result` 权威，`game_over` 为同版本可选通知；`reason/draw_reason` 可扩展字符串（v1 现为 `five`/`draw`、`full_board`） | schema；D-09；live 终局实例 `reason=five, winning_cells=[...5]` |
| 棋盘快照 | `cells[]` 行主序（`index = y*size+x`，本次 live 验证 `cells[7*15+7]="black"`）；`move_count` 必填；`move_history[]`；`legal_moves[]`；`forbidden_points?[]{x,y,reason_code,reason_text?}`；`geometry{size,win_length}`；`position_hash`；`active_request_id`（仅 `ai_thinking` 非 null）；`players`；`result` | schema；live |
| 候选/统计 | `Candidate{x,y,visits?,q?,prior?,score?}`（仅 x,y 必填）；`SearchStats` 必填 `elapsed_ms,simulations,nodes,depth,nps,engine_id`，可选 `evaluations,threads_effective,seed_used,engine_version,evaluator_id,evaluator_version,model_id,model_version,model_sha256,fallback_used,fallback_reason`；live 候选含 `prior/q/score/visits`，**q 可为 -1**（引擎 Q 值） | schema；live 实例 |
| `search_finished` 附带 | `stop_reason?`、`cancel_cause?`、`best`（可 null）、`candidates[]`、`stats`、`root_value?`、`pv?`、`effective_search?`（本次实际生效配置）、`limits_applied?`（上限表 `*_max`）、`config_hash?`、`error?` | schema；G4 |
| 记录 | `get_record → {record: GameRecord}`（当前会话）；进行中 `result:null`；`moves[i]` 基础 `ply,color,x,y,source` + 仅 AI 着法可选 `visits`（稀疏 `[[action_index,visits],...]`，报告候选、最多 `max_candidates`、`visits>0`）、`root_value?`、`simulations?`、`elapsed_ms?`；`search_stats[]`；`engine_ids/model_ids` 始终输出；`final_hash`；`new_game` 后旧会话 `session_not_found`（不可再 `get_record`） | schema；G5；`protocol-v1.md` |
| 错误模型 | `ProtocolError{code,message,retryable,details?,request_id?,state_version?}`；稳定码：`parse_error`（以 `evt error`）、`invalid_request`、`not_ready`、`unsupported`、`unknown_rule`、`unknown_engine`、`unknown_model`、`invalid_config`、`out_of_range`、`version_conflict`、`illegal_move`、`not_your_turn`、`game_over`、`search_in_progress`、`requires_new_game`、`session_not_found`、`engine_failed`、`internal`；未知 `code` 必须容忍 | `protocol-v1.md`；schema |
| 传输/安全 | stdio NDJSON（一行一个信封；EOF 排空活动搜索后退出）与本机 WS（仅 Windows 实现；127.0.0.1；**无 TLS/无鉴权/`Origin` 不校验**；单帧 4 MiB）；`name` 支持任意命令的通用错误响应（`resp_error_generic`） | `protocol-v1.md`；P2 README |
| 消费端结论 | 前端 v0.4：G1–G8 全部关闭；mock 34/34；真实 stdio 32/32（raw 100/100、99/99）；真实 WS 9/9（raw 21/21）；协议可被独立客户端消费 | `_team/reports/five-p2-frontend/` |

### 2.2 v0.1 的 UI 接口需求 I1–I10 是否被协议覆盖

| # | v0.1 需求 | 冻结协议 v1 / schema 1.0.1 对应 | 结论 | P3 UI 约定 |
|---|---|---|---|---|
| I1 | 不实现规则也能高亮胜因/禁手 | `GameResult{winner,reason,draw_reason?,winning_cells?,foul{player,move,reason_code,reason_text?},reason_text?}`；`state.result` 权威、`game_over` 同版本通知 | **已覆盖**（P2 运行时仅 freestyle：`five`/`draw`+`full_board`；`foul` 为规则插件预留） | 胜线仅用 `winning_cells` + capability `winning_cells`；禁手用 `foul.move` × 标记 + `reason_text`；`reason` 已知值本地化（`five`→五连、`draw`+`full_board`→满盘和棋），未知值用 `reason_text` 或“对局结束”；不本地判胜 |
| I2 | 悬停/点击知道禁手与可下点 | `StateSnapshot.legal_moves[]`（必填）、`forbidden_points[]`（可选 `{x,y,reason_code,reason_text?}`）、`get_legal_moves`；`RuleInfo.capabilities.forbidden_modes/openings`；live capability `legal_moves` | **已覆盖**；P2 freestyle `forbidden_modes=["none"]`、live 不输出 `forbidden_points` | 只有 `phase=human_turn` 且 `legal_moves` 含该点才允许点击发送（显示层预判）；`forbidden_points` 存在时显示 × + 原因且不发送；数据缺失时仍可发送、由服务端 `illegal_move` 拒绝；不计算 |
| I3 | 区分 AI/提示/分析搜索 | `ThinkingPayload`/`SearchFinishedPayload` 的 `purpose ∈ ai_move|hint|analyze` + `request_id`；`request_ai` 同步 `state(ai_thinking)` + `active_request_id`；`request_hint` 无 state；`analyze` P2 `unsupported` | **已覆盖**（`analyze` 未启用） | 每类搜索按 `request_id + purpose` 独立跟踪；提示/分析结果绝不落子；P3 不提供分析入口（O14）；过期 request 的事件丢弃 |
| I4 | 思考统计与能力差异 | `SearchStats`、`ThinkingPayload{request_id,purpose,state_version,elapsed_ms,stats,candidates,best?}`、`SearchFinishedPayload.effective_search/limits_applied`、`EngineInfo.capabilities.depth_semantics/uses_evaluator/supports_*`、`hello.difficulties/limits/models/engines` | **已覆盖**；classic `depth_semantics=upper_bound`；`evaluations` 省略；`Candidate` 仅 `x,y` 必填；`q` 可为负 | 只显示存在字段；深度标“实际深度（上限语义）”；候选条优先 `visits`（缺失则仅列坐标），`q` 只放详细并标“Q 值”，不叫胜率；`effective_search` 是本次生效、`limits_applied` 是上限表，不可混用；`fallback_used/fallback_reason` 触发回退提示 |
| I5 | 取消/超时后 UI 的过渡 | `cancel` 语义；`outcome=completed|cancelled|error`；`stop_reason` 六值；`undo` 的 `superseded`；AI 错误路径见 §2.1 | **已覆盖**；取消不落子+`state(ai_turn)`；预算耗尽 `completed` 正常落子；错误实现路径补发 state（文档未单列，UI 需容忍） | 取消/错误后进入**暂停的 `ai_turn`**（不自动重试）；预算耗尽不报错；`search_finished` 后先等对应 `state` 再发带 `expected_version` 的命令（G7）；错误若无 state 则 `get_state` 对账 |
| I6 | 设置界面完全由能力驱动 | `hello.rules[]`（`display_name/description/capabilities/config_schema/default_config/default_config_hash/presets`）、`engines[]`（`capabilities/option_schema/defaults`）、`models[]`（`available/unavailable_reason/...`）、`difficulties[]`（`display_name/search/engine_id/model_id`）、`default_game`、`limits`、`feature_flags`、`capabilities[]` | **已覆盖**；P2 实际规则仅 `freestyle-gomoku`（`config_schema` 有 `overline_win` 布尔 + default preset）；实际难度仅 easy/medium/hard | 设置**不写死**规则/难度/模型/上限：规则字段按 `config_schema` 渲染，初始值取 `default_config`/`presets`；难度/引擎/模型/上限读 hello；已知 id 本地化（如 easy→入门）否则用 `display_name`；`engine_options` 按 `option_schema` 白名单；越界 `out_of_range` 字段级报错 |
| I7 | 错误可理解、可恢复 | `ProtocolError`（code/message/retryable/details/request_id/state_version）；稳定码 + 可扩展；`resp_error_generic` 使未知命令错误也合规；`parse_error` 为 `evt error` | **已覆盖**（P2 服务端 `message` 为英文；`details` 关键字段：`field/current_state_version/active_request_id/supported_versions/reason/ply_count`） | 按 `code` 本地化（§3.6），未知 code 显示 `message`；`retryable` 决定是否展示重试；`version_conflict` 触发 `get_state` 对账；`out_of_range` 定位到字段；`search_in_progress` 禁用重复提交；不展示堆栈 |
| I8 | 记录与复盘 | `get_record → GameRecord`（moves/source/trace/search_stats/identity/result/final_hash/规则与版本元数据）；进行中 `result:null`；仅当前会话；`analyze` 未启用；无完整全根每步 visits（P4A） | **已覆盖 P3 回放/结果/录制统计**；**不含**实时评估/完整 visits/服务端持久化 | 复盘只读：手数/回放来自 `moves`；AI 着法可展示录制候选和 `search_stats`；不显示胜率曲线/“重新分析”；切新局前先抓取并缓存 `GameRecord` 才能复盘上一局；`engine_ids/model_ids` 为空时如实显示“无搜索记录” |
| I9 | 新对局/执子/开局阶段 | `GameSpec{rule_id,rule_version?,rule_config,players{black,white},first_player?,search?,seed?}`；`PlayerSpec{type:human|ai,difficulty?,search?}`；`hello.default_game`；`phase` 五态；`RuleInfo.capabilities.first_players/openings`；`set_options`（规则字段→`requires_new_game`） | **已覆盖默认规则**；无 Swap2 等开局阶段（P2 范围外；`openings=["none"]`） | P3 设置构造 `GameSpec`：执黑/执白/随机（UI 本地随机）；AI 一方带 `difficulty` 与可选 `search` 覆盖；`first_player` 依规则能力；规则变更只在新局生效；不假设开局阶段 UI |
| I10 | 版本/未知字段/重连 | 协议版本协商；未知字段忽略、未知事件忽略、未知命令 `unsupported`；`hello` 幂等复用会话；`get_state`；断线取消活动搜索；`session_not_found`；stdio/WS 同 schema | **已覆盖**（WS 仅开发本机、无 TLS/鉴权；生产桌面用 stdio sidecar） | 启动只发 `hello`；重连后 `hello → get_state`；按 `phase` 恢复；`session_not_found`/无会话 → 提示并新局；旧 session / 旧 `state_version` / 过期 `request_id` 的事件丢弃；`hello` 未完成前不发其他命令 |

**结论**：v0.1 的 I1–I10 均被冻结协议覆盖（I8/I9/I3 的部分能力按 P2 范围受限，已如实标注）。v0.1 中原本“待协议提供”的项（胜因格、禁手点、取消语义、撤销响应 state、难度/上限/模型元数据）在 schema 1.0.1 中已存在；**P3 不需要改协议**。剩余非 P3 项：实时 `analyze`（P4）、禁手规则插件、开局阶段（Swap2 等）、完整每步 visits（P4A）、服务端多局历史。

### 2.3 对 UI 的硬约束（来自冻结协议）

1. **UI 只通过协议访问引擎**：只依赖 schema/生成的类型；不链接规则/搜索库、不复制规则；不自行判定合法点/禁手/胜负/胜因格/悔棋步数/开局状态。
2. **`state` 是唯一权威**：`cells`（行主序 `y*size+x`）、`legal_moves`、`move_history`、`phase`、`state_version`、`result` 都来自 `state`；`move_made`/`game_over`/`search_finished` 只用于提示与动画，不直接改棋盘；`game_over` 与 `state.result` 幂等去重。
3. **`state_version`**：仅新快照 +1。`thinking`、`hint` 不产生 state。使用 `expected_version` 的命令（`make_move`、`undo` 必填；`request_ai`/`request_hint`/`set_options`/`get_legal_moves` 可选）必须用最新已应用的版本；**G7：收到 `search_finished` 后不要立即发带 `expected_version` 的命令，先等对应的 `state`（或 `move_made`+`state`）并应用**。
4. **显式 AI**：`make_move` 后状态是 `ai_turn`；由 UI 决定何时发 `request_ai`（P3：在人类落子/新局 AI 先手等场景自动发；在用户主动取消或 AI 出错后**不自动重发**，进入暂停态等用户点“继续”）。
5. **取消/预算/错误**：`cancel` 只取消当前 `request_id`；取消后 `ai_turn` 不落子；预算耗尽 `completed` 正常落子；`outcome=error` 进入暂停并提示；`stop_reason` 仅用于详细说明，不决定是否报错。
6. **悔棋**：`undo` 默认一步撤销“人类最近一手及其后所有着法”；响应含完整 `state`（与随后同版本 `state` 事件去重）；思考中先 `superseded` 再响应；无人类着法返回 `no_human_move`；终局可悔。
7. **能力开关**：`hello.capabilities` 决定入口显示（`hint`、`undo`、`record`、`thinking_candidates`、`search_stats`、`legal_moves`、`winning_cells`）；`feature_flags.analysis === true` 才考虑展示分析入口（P3 不会为真）；未知能力/字段忽略；未知 `reason`/`draw_reason`/`error.code` 容忍。
8. **新局即新会话**：每次 `new_game` 新 session，旧会话 `session_not_found`；旧活动搜索 `superseded` 事件在响应前；切新局前若需保留复盘，先 `get_record` 并本地缓存。
9. **错误模型**：按 `code` 映射文案并决定是否展示重试；`version_conflict` 后调用 `get_state` 对账并采用 `details.current_state_version`；`search_in_progress` 显示 `active_request_id` 对应任务进行中；`retryable` 只影响重试入口，不自动重试破坏性操作。
10. **传输**：桌面 Tauri 走 stdio sidecar（无端口）；浏览器开发/验证走本机 WS（127.0.0.1、无 TLS/鉴权/Origin，**不可暴露公网**）；两者使用同一 schema；重连流程与 session 清理由壳/传输层管理，但 UI 必须处理断线状态与 `session_not_found`。

### 2.4 v0.1 原型/文案 vs 冻结协议：修正清单（P3 实现必须照此）

| v0.1 原型/文案（示意） | 冻结协议事实 | v0.2 / P3 要求 |
|---|---|---|
| 人类落子后直接显示“AI 正在思考” | `make_move` 后 `phase=ai_turn`；须显式 `request_ai` 才 `ai_thinking`（D-02） | UI 在 `ai_turn` 自动发 `request_ai`；取消/出错后暂停，不自动重发；不假设服务端自动 AI |
| 取消后“采用当前最佳”作为选项 O5 | 已定：取消 = 不落子，回 `ai_turn`（`state_version+1`）；预算耗尽 = `completed` 正常落子 | 取消后标题“AI 思考已取消”，主操作“让 AI 继续走”，次操作“悔棋”；无“采用 best-so-far”路径 |
| 思考中禁用悔棋（O6 原建议） | G3：服务端支持思考中 `undo`（`superseded` 先于响应；`applied_plies=1` 撤回人类最近一手；无迟到 AI 落子） | 默认允许（O6 推荐 A）并写明“取消思考并悔棋”；若选简化 B 则按钮禁用+提示“先取消或等待”，不得假装协议不支持 |
| 终局结果卡只有“复盘本局 / 再来一局” | G3 允许终局后 `undo`（`result=null`） | 若 O6=A，结果卡增加次要入口“悔棋继续”；若不做，明确不展示入口 |
| 难度：入门/中级/高级/大师/自定义 五档 | `hello.difficulties` 实际只有 easy/medium/hard；high/master 是 P4；自定义 = 显式 `search` 覆盖预设字段 | 动态渲染 hello 实际难度；已知 id 本地化（easy→入门、medium→中级、hard→高级），未知用 `display_name`；“大师”在 P4 前不显示；自定义=在预设上填写显式覆盖 |
| 上限示例：时间 30,000 ms、线程 8；模型 m1-v0.2 | 实际：时间 1–60000（默认 1000）、模拟 1–5,000,000、深度 1–64、线程 1–逻辑核数（本机 4）、候选 1–225；模型来自 hello（如 `nn-preview` 不可用、`uniform-v1` 可用） | 所有范围来自 `hello.limits`；越界错误以 `out_of_range` 的 `details.field` 定位，不静默钳制；模型列表/可用状态来自 `hello.models`；不写死模型名 |
| 设置规则下拉含“连珠 · 禁手 / Swap2 插件” | P2 只注册 `freestyle-gomoku`，`config_schema` 仅 `overline_win`（“长连也算胜”）+ 默认 preset；连珠/Swap2 是后续规则插件 | 只渲染 `hello.rules` 返回的规则与 `config_schema` 字段；不展示不存在的插件选项；规则字段改动只在新局生效 |
| 复盘卡：胜率 71% / 胜率曲线 / “重新分析当前局面” | `analyze` P2 未启用（`unsupported`）；`GameRecord` 只有 AI 着法候选 `visits`（≤`max_candidates`）、`root_value?`、`simulations?`、`elapsed_ms?` 与 `search_stats`；无胜率/全根每步 visits | P3 不显示实时评估/曲线/重新分析（O14）；复盘只展示录制数据：棋谱回放、结果、规则、引擎/模型身份、AI 着法录制统计（可折叠）；分析入口隐藏 |
| 候选条显示“Q 62%”并当作胜率 | `Candidate` 只有 `x,y` 必填；`visits/q/prior/score` 可选；`q` 是引擎 Q 值，可为负（live 出现过 `q=-1`）；classic 的 Q 语义为估值，不是胜率 | 候选条以 `visits` 为主；`q` 仅放详细并标“Q 值（引擎估值，非胜率）”；`prior/score` 默认不显示（引擎专属）；缺失字段隐藏 |
| 深度：显示“9 / 上限内” | classic `depth_semantics=upper_bound`；实际 `depth` 是达到的树深；`stop_reason` 可 `max_depth/time_limit/max_simulations/deadline`；预算耗尽仍 `completed` | 统计卡标“实际深度（上限语义）”；详细区可显示 `stop_reason` 与 `effective_search`；不把达到深度/时间上限当作错误 |
| “保存并开始新对局”直接覆盖当前局 | `new_game` 新会话；旧活动搜索 `superseded`（事件在响应前）；旧会话不可访问 | 有落子时先确认；若需保留上一局复盘，切新局前先 `get_record` 缓存（O10）；成功新局后清空所有派生 UI（候选/提示/胜线/评估/pending） |
| 执子：黑/白/随机；AI 先手直接等人落子 | `players{black,white}` 为 human/ai；`first_player` 可选；freestyle `first_players=["black"]`；AI 先手时 `new_game` → `state(ai_turn)` | 随机是 UI 本地随机选择执黑/执白；AI 先手后自动 `request_ai`；`first_player` 只取规则允许值 |
| 回退：“模型 m1-v0.2 加载失败” | `fallback_reason ∈ model_not_found/model_unavailable/evaluator_unavailable/evaluator_incompatible/evaluator_not_used`；classic `uses_evaluator=false`；`stats.model_id` 可为 null | 顶栏/提示按实际 `stats.engine_id/model_id + fallback_used/fallback_reason` 显示；按 reason 映射文案（§3.6）；仅首次变化提示一次，不重复弹 |
| 错误文案通用一句 | 18 个稳定错误码 + `details` + `retryable` + 可扩展 code；服务端 `message` 为英文 | 按 §3.6 本地化；未知 code 用 `message`；`version_conflict` 自动 `get_state` 对账；`no_human_move` 等 reason 单独文案 |
| 走 WS 端口 + token | P2 WS 仅本机、无 TLS/无鉴权/不校验 Origin；无 token；stdio 是桌面安全路径 | 浏览器开发用 WS；Tauri 桌面用 stdio sidecar（不开端口）；UI 不接触任何密钥/令牌；不将 WS 暴露公网 |

---

## 3. 状态与文案（v0.2 补齐协议对齐）

> 视觉稿可继续参考 v0.1 的 A 方向原型与截图；沿用其卡片/按钮/字号/颜色令牌。下方是**状态机与文案规格**，实现时以协议事实为准。状态图也见 [`diagrams/p3-state-machine-v0.2.svg`](./diagrams/p3-state-machine-v0.2.svg)；看板版见 [`mockups/p3-review-board-v0.2.html`](./mockups/p3-review-board-v0.2.html)。

### 3.1 状态机（阶段与关键流转）

```mermaid
flowchart LR
  H["human_turn<br/>轮到你落子"]
  A["ai_turn<br/>AI 待落子"]
  P["ai_turn · 暂停<br/>已取消 / 搜索失败"]
  T["ai_thinking<br/>AI 思考中"]
  G["game_over<br/>state.result 权威"]
  H -->|make_move| A
  H -->|make_move 终局| G
  H -->|request_hint → search_finished hint| H
  H -->|undo G3| H
  A -->|UI 自动 request_ai| T
  T -->|search_finished completed → move_made → state| H
  T -->|completed + 终局| G
  T -->|cancel user → state| P
  T -->|search_finished error → state| P
  T -->|undo → superseded 事件 → undo state| H
  P -->|用户点“让 AI 继续走” → request_ai| T
  P -->|undo 撤回人类最近一手| H
  G -->|undo 可选 O6| H
```

要点：

- **自动 `request_ai` 的时机**：`new_game` 后若 `phase=ai_turn`（AI 先手）、`make_move` 后 `phase=ai_turn`、默认 `undo` 后若 `phase=ai_turn`（显式撤 AI 一手）→ UI 自动发送 `request_ai(expected_version=当前版本)`。**用户主动 `cancel` 后或 AI 搜索 `outcome=error` 后**进入暂停态，不自动重发；由用户点“让 AI 继续走”。重连后同样不自动重发，按 `state.phase` 呈现并在 `ai_turn` 显示继续按钮。
- **`request_hint` 不产生 state**：提示结果只影响提示卡/提示环；人类落子会以自己的 `make_move` 流程 `superseded` 正在进行的提示搜索（事件在响应前）；提示结果永远不落子。
- **新局**：任意阶段点“新对局”→ 确认 → `new_game`；旧搜索先 `search_finished(cancelled,superseded)`，随后新 `state@1`；旧会话后续事件全部丢弃。
- **断线**：连接断开时服务端清理活动搜索；UI 锁定并显示重连；重连后 `hello → get_state`，按 `phase` 恢复（若 `session_not_found`/服务已重启 → 当前对局不可恢复，提示并进入新局流程）。

### 3.2 AI 搜索相关状态（思考 / 取消 / 超时 / 错误 / 回退）

| 状态 / 触发 | 服务端事实（事件顺序） | UI 呈现 | 用户可做 / 禁止 | 建议文案 |
|---|---|---|---|---|
| 人类落子后 · AI 待落子 `ai_turn` | `make_move`: resp → `move_made` → `state(ai_turn)`（或终局 `game_over`）；不自动思考 | 棋盘显示新子；短暂“AI 准备落子…”；随后自动进入思考态 | 用户无需操作；UI 自动 `request_ai`；如同步被拒（如 `invalid_config`）显示错误并保留 `ai_turn` 暂停态 | 短暂：“AI 即将思考…” |
| AI 思考中 `ai_thinking` | `request_ai`: resp `{request_id}` → `state(ai_thinking, active_request_id, state_version+1)` → `thinking*`（purpose=`ai_move`，约 100ms 节流，无 state） | 标题“AI 正在思考”；副标题“白棋 · AI 正在计算第 8 手”；思考卡：用时（`elapsed_ms`，可在两次事件间平滑显示）、模拟、实际深度、nps；候选条（`visits` 条形，坐标；`q` 放详细）；棋盘候选环（最多 3 个，按服务端顺序）；辅助“正在计算”小点 | 允许：取消（Esc/按钮）；若 O6=A：悔棋（取消并撤回）；看棋谱。禁止：落子、提示；新对局需确认 | 按钮：“取消思考 Esc”；候选详细标签：“模拟 · 实际深度（上限语义） · nps”；辅助：“AI 正在计算，可随时取消” |
| 用户取消（进行中） | 点击 → `cancel(request_id)` → resp `{cancelled:true}` → `search_finished(outcome=cancelled, cancel_cause=user)` →（`ai_move`）`state(ai_turn, state_version+1, 不落子)` | 按钮变“正在取消…”并禁用；收到 `search_finished`/`state` 后：清候选环/候选条；标题“AI 思考已取消”；副标题“AI 尚未落子 · 当前第 7 手后”；主操作 [让 AI 继续走]；次操作 [悔棋] [新对局] | 可：让 AI 继续走（`request_ai`）、悔棋（G3 默认撤回人类最近一手→`human_turn`）、新对局、看棋谱。**不自动重发**；提示禁用（非人类回合） | toast：“已取消 AI 思考。”；卡片：“AI 思考已取消” / “AI 尚未落子。可以继续让 AI 落子，或悔棋撤回你最近的一手。”；按钮：“让 AI 继续走” |
| 取消未命中（已完成/已结束） | resp `{cancelled:false}`；随后正常 `search_finished`/`state`/`move_made` | 不报错；按钮恢复；按最终 state 进入下一阶段 | 无 | 无（或 toast“AI 已落子”） |
| 达预算 / 超时 | `search_finished(outcome=completed, stop_reason=time_limit|max_simulations|max_depth|deadline|terminal)` → `move_made` → `state` → 可选 `game_over` | 正常进入下一阶段/终局；**不弹错误**；可在思考详情折叠区显示 `stop_reason`；不打断动画 | 正常继续 | 不显示错误；可选低干扰 toast（polite）：“已达时间上限，AI 已落子 H8。” |
| AI 搜索失败 `outcome=error` | `search_finished(outcome=error, error{code,message,retryable,request_id,state_version})`；实现路径随后 `state(ai_turn, state_version+1)`（不落子）；若未收到 state → `get_state` 对账 | 清候选；进入暂停态：标题“AI 暂时无法完成思考”；副标题“AI 尚未落子 · 可重试”；错误卡显示本地化原因 + [重试] [悔棋] [详情] | 可重试（`request_ai`）或悔棋/新对局；**不自动无限重试**；`retryable=false` 仍允许用户手动重试 | “AI 暂时无法完成思考：{本地化原因}。你可以重试，或悔棋撤回你最近的一手。”；详情：“code / request_id / 原始 message” |
| 模型/评估器回退 | `search_finished.stats.fallback_used=true` + `fallback_reason`；`effective_search` 为实际回退配置；`stats.engine_id/model_id` 为实际身份 | 顶栏芯片显示实际引擎（如“经典 MCTS”）；**首次发生或原因变化时**显示琥珀通知条一次：“已回退到经典 MCTS（原因）”，含 [详情]；思考卡详细区显示实际 engine/model | 可继续对弈；可在设置里换模型/引擎；不重复弹窗 | “已回退到经典 MCTS：{原因}。”原因映射：`model_not_found`→模型不存在；`model_unavailable`→模型不可用；`evaluator_unavailable`→评估器不可用；`evaluator_incompatible`→评估器不兼容；`evaluator_not_used`→当前引擎不使用评估器；未知→`fallback_reason` 原文 |
| 思考中悔棋（O6=A） | `undo(expected_version=当前 state_version)` → 先 `search_finished(cancelled, superseded)`（在响应前）→ resp `{applied_plies:1, state_version, state}`（`human_turn`）→ `state` 事件同版本 | 清候选/提示；按响应 `state` 重绘（撤回人类最近一手，AI 未落子）；toast | 成功后轮到你；可继续落子/提示；不自动重发 AI；不重复点击 | toast：“已取消 AI 思考并悔棋，回到第 6 手后。”；按钮提示（title）：“取消 AI 思考，并撤回你最近的一手” |
| 用户点“让 AI 继续走” | 暂停 `ai_turn` → `request_ai(expected_version=当前版本)` → 同上思考流程 | 同“AI 思考中” | 同思考中 | 同“AI 思考中” |

### 3.3 悔棋：G3 默认语义与 v0.1「思考中禁用」的差异

**协议/G3 定稿（服务端已实现并经前端 live 验证）**

- 省略 `plies`：撤销**人类棋手最近一手及其后的所有着法**。AI 已回应：通常 2 手（AI 手 + 人类手）；AI 未回应/双人：1 手；人类尚未落子（空盘、AI 先手后仅 AI 落子等）：`invalid_request` + `details.reason="no_human_move"`。
- 终局后可悔棋（`applied_plies` 按上述；`result` 变 `null`，回到 `human_turn`）。
- 活动搜索先取消：`search_finished(outcome=cancelled, cancel_cause=superseded)` 在 `undo` 响应**之前**；思考中 `undo` → `applied_plies=1`（撤回人类最近一手），无迟到 AI 落子。
- 响应 data **含完整 `state`**：`{applied_plies, state_version, state}`，随后同版本 `state` 事件（前端需按版本去重）；显式 `plies` 仍支持（正整数且不超过历史；否则 `invalid_request`，`details.ply_count`）。
- 协议明确：**UI 可在 `ai_thinking` 中禁用悔棋；服务端语义不受影响**。

**v0.1 的假设与差异**：v0.1 写“思考中禁用悔棋（请先取消思考）”。按 G3，服务端实际可一步完成“取消搜索 + 撤回人类最近一手”，两步法只是 UX 取舍，不是协议限制：

| 方案 | 交互 | 优点 | 代价 |
|---|---|---|---|
| **A（推荐）思考中允许悔棋** | 按钮/`U` 在 `ai_thinking` 可用，文案“悔棋（取消思考并撤回）”；点击后处理 `superseded` 事件、etc. | 误点可立即恢复；与 G3 能力一致；不必先取消再悔 | 交互/状态机稍复杂；需测 `superseded` 顺序与双击防重入 |
| B（简化）思考中禁用 | 禁用 + 说明“请先取消思考或等待 AI 落子”；用户先“取消思考”→再“悔棋”（`ai_turn` 暂停下默认撤回 1 手） | P3a 实现最简；协议仍合规 | 多一步；用户可能不理解为什么不能直接悔 |

**推荐**：O6 选 A；终局结果卡增加次要入口“悔棋继续”（`undo` 默认；若只有 AI 一手—例如 AI 先手且人类未落子—按钮不显示；服务端会返回 `no_human_move`）。**P3a 若要压缩范围，可先 B，P3b 升 A**。

**UI 规则（与 O6 选择无关）**：

- 仅当 `hello.capabilities` 含 `undo` 时显示入口；`phase=game_over` 时结果卡提供入口（若 O6=A）；`phase=human_turn` 且历史里存在 `source="human"` 的着法时可用；`phase=ai_turn`（暂停）时可用（默认撤人类最近一手）；`phase=ai_thinking` 按 O6 决定；`phase=waiting` 不显示；复盘只读模式下不显示。
- 无人类着法（如 AI 先手、双人模式下尚无人类落子等）按钮禁用并 title 说明“还没有你的落子可以悔棋”；若仍被服务端拒绝，按 §3.6 `invalid_request + reason=no_human_move` 文案处理，不报错弹窗。
- 成功后清除本地所有派生状态（候选、提示、胜线、pending、悬停）；按 `undo` 响应里的完整 `state` 重绘；不自己重算棋盘。
- 失败：`version_conflict` → `get_state` 对账；`search_in_progress` → 提示有搜索进行中（若 O6=A 应已被 `undo` 接管，极少见）；`invalid_request`（`no_human_move` / `ply_count`）→ 具体文案；不改变棋盘。

**文案**：

- 思考中悔棋成功：“已取消 AI 思考并悔棋，回到第 6 手后。”；普通悔棋：“已悔棋，回到第 6 手后。”；终局悔棋：“已悔棋，继续对弈。”
- 无人类着法：“还没有你的落子可以悔棋。”；`ply_count`：“没有那么多步可以悔。”（服务端 `message` 可英文，UI 按理由本地化）
- 按钮禁用 title：“AI 思考中，请先取消或等待 AI 落子”（仅方案 B）。

### 3.4 提示（hint）

- 入口：`hello.capabilities` 含 `hint`，`phase=human_turn`，且当前无进行中的提示/分析；AI 思考中禁用并 title 说明。提示不改变 `state_version`、不产生 `state`、不落子。
- 请求：`request_hint(expected_version?=当前版本, search?)` → resp `{request_id}` → `thinking*(purpose=hint)`（约 100ms 节流）→ `search_finished(purpose=hint)`。在提示计算期间，人类仍可落子（`make_move` 会先 `superseded` 提示搜索，事件在响应前），UI 在收到新 state 时清除提示态；也可点“取消提示”（`cancel(request_id)`）。
- 结果（`outcome=completed`）：棋盘在 `best` 点显示**金色提示环**（与朱砂末手点/候选环形状区分）+ 侧栏提示卡：`建议 H8`、引擎/等级、`模拟 1,500 · 用时 0.8s`（只显示真实存在的字段）、按钮 [按此落子] [忽略]；`按此落子` 走正常 `make_move`（需 `human_turn` + `legal_moves` 含该点），不自动落子；`忽略` 仅清 UI。
- 结果（`cancelled`）：清提示卡/环，可重试；`outcome=error`：提示卡显示本地化原因；`search_in_progress`（同步错误）：说明已有搜索，不重复请求。
- 状态变化（落子、悔棋、新局、重连、切复盘）后清除提示；切新局/悔棋/落子不需要手动 `cancel` 提示（服务端会 `superseded`）。
- 文案：计算中“正在计算提示…”；结果建议“建议 H8”；取消“已取消提示。”；错误“提示暂时不可用：{原因}”。候选字段同 §3.2（`visits` 为主，`q` 只放详细）。

### 3.5 复盘 / 回放（P3：录制数据，不做实时分析）

- **能复盘什么**：`get_record` 返回当前会话的 `GameRecord`：`moves[]`（`ply,color,x,y,source`）、`result`（进行中为 null）、规则/配置/版本字段、`engine_ids/model_ids`、`search_stats[]`、AI 着法可选 trace（`visits` 仅候选、≤`max_candidates`、`root_value?`、`simulations?`、`elapsed_ms?`）、`final_hash`。终局后会话仍存活，可随时 `get_record`；**`new_game` 后旧会话不可访问**。
- **P3 复盘界面**：只读棋盘（Canvas 2D）+ 手数标记（O7 仅复盘显示）+ 回放控制（⏮◀▶⏭ / 第 n/N 手 / 显示手数）+ 棋谱列表 + 对局信息（结果/原因/规则/执子/引擎/模型/手数）；若选中手为 AI 着法且记录带 trace，可展开“该手录制统计”：候选坐标+录制 visits（最多 `max_candidates`）、`root_value`（如有）、`simulations`、`elapsed_ms`；`search_stats` 可按手数列出（`elapsed_ms/simulations/depth/nps/engine_id...`，只显示存在字段）。
- **不做的**：胜率曲线/评估条/“重新分析当前局面”/任何未由引擎返回的评估（O14）。`analyze` 在 P2 为 `unsupported`；P4 启用后按 `feature_flags.analysis === true`（或 hello 能力）动态显示分析入口；在那之前不显示占位数字。
- **数据来源与入口**：
  - 终局结果卡“复盘本局”→ 当前会话 `get_record`（或已有缓存）；顶栏“复盘”→ 最近一局（当前会话或已缓存上一局）。
  - 切新局（“再来一局/新对局”）前，若能力含 `record`，先 `get_record` 并缓存为“上一局”（内存；可选 localStorage 持久化，跨重启不承诺，O10）；若 `get_record` 失败，仍可继续新局但“复盘上一局”不可用并提示。
  - 复盘只读：不发送 `make_move`/`undo`/`request_ai`/`request_hint`；棋盘不可落子；提示/悔棋入口隐藏；切回对弈前不改变服务端状态（若当前会话仍在进行中则“回到对弈”显示当前真实对局；若已结束则“再来一局/返回对弈”）。
  - 若 `hello.capabilities` 不含 `record`：隐藏复盘入口，不显示空壳页面。
- **回放与手数**：棋盘按 `moves[0..k]` 重建（使用 `cells` 的坐标映射 `x,y`，只做显示；不判规则）；选中手数变化时只重绘本地录制数据，不发协议请求（P3 无分析）；首手/末手/前后手快捷键（←/→/Home/End）仅在回放控件或棋盘聚焦时生效。
- **文案**：标题“复盘”；副信息“第 8 手 / 共 9 手 · 黑棋五连”；`record.result==null` 时顶部标“对局进行中 · 录制数据”；无 AI 搜索记录时“本局没有引擎搜索记录”（绝不编造）；没有可复盘记录时“还没有可复盘的棋局”。
- **回退**：若未来 `GameRecord` 增加了字段/未知 `reason`：按未知字段忽略、未知 reason 用 `reason_text`/通用“对局结束”降级，不崩溃。

### 3.6 错误码与文案映射（P3 建议；`code` 可扩展，未知 code 用服务端 `message` 兜底）

| `code`（及 `details`） | 用户可见文案（建议） | 处理 / 重试 |
|---|---|---|
| `parse_error`（`evt error`，无响应 id） | “收到一条无法解析的消息，已忽略。” | 记录诊断；连接继续；不弹阻断框（开发态可见） |
| `invalid_request` · `details.reason=no_human_move` | “还没有你的落子可以悔棋。” | 不改变局面；禁用态修正 |
| `invalid_request` · `details.field` / `details.ply_count` | “请求无效：{field 对应说明 / 悔棋步数超过历史}。” | 字段级/操作级提示；可修正后重试 |
| `not_ready` | “引擎尚未就绪，请稍后重试。” | 等待 `hello` 完成；可重试 |
| `unsupported`（`details.supported_versions`） | “当前版本不支持此功能。”/版本不匹配：“协议版本不兼容（服务端支持 1.0）。” | 隐藏/禁用不可用入口；版本不匹配时阻断并给更新指引 |
| `unknown_rule` | “找不到所选规则，请重新选择。” | 重新 `hello` 后刷新设置 |
| `unknown_engine` | “找不到所选引擎。” | 设置中重选可用引擎 |
| `unknown_model` | “找不到所选模型。” | 重选模型或“不开模型” |
| `invalid_config`（`details.field`） | “配置无效：{field}。请检查后重试。” | 字段级错误；保留表单 |
| `out_of_range`（`details.field`） | “参数超出允许范围（{field}）。上限请见该项提示。” | 字段级错误，不静默钳制；不自动改成上限值 |
| `version_conflict`（`details.current_state_version`） | “局面已更新，已为你同步到最新状态。” | 不报红；调用 `get_state` 对账、应用新 state、清除 pending；按 `retryable` 决定是否提示重试 |
| `illegal_move` | “这个位置不能落子（已有棋子或不是合法落点）。” | 保留轮次；pending 清除；用 state 重绘；`aria-live=assertive` |
| `not_your_turn` | “还没轮到你落子。”/“AI 正在思考。” | 禁用态修正；不改变 state |
| `game_over` | “对局已经结束。” | 切到终局状态（若 UI 尚未收到 state，则 `get_state`） |
| `search_in_progress`（`details.active_request_id`） | “已有搜索在进行中，请稍候或先取消。” | 禁用重复提交；可按 request_id 取消后重试 |
| `requires_new_game` | “规则设置将在新对局中生效。” | 提示“保存并开始新对局”，不静默应用；无红错 |
| `session_not_found` | “当前对局已失效，请开始新对局。” | 清理本地派生状态；进入新局/重连流程；若已缓存记录仍可复盘 |
| `engine_failed` | “引擎未能给出合法落子，请重试。” | 按搜索错误暂停态处理；可重试/悔棋 |
| `internal` | “引擎内部错误，请重试。” | `retryable` 为 true 才显示重试；否则给“重新开始/详情” |
| 未知 `code` | 优先服务端 `message`；否则“操作失败（{code}）。” | 不崩溃；`retryable` 决定是否可重试；详情可复制 |

- 错误统一带 `retryable`；UI 不自动重试破坏性/有状态操作（`make_move`/`undo`/`new_game`）；只对“继续 AI 思考”等明确用户动作提供重试按钮。
- `version_conflict` 后不要直接拿 `details.current_state_version` 当新状态用——**调用 `get_state` 获取完整快照**再应用。
- 服务端 `message` 为英文技术文案：已知 `code`/`reason` 用上表本地化；未知回退 `message` + 可复制的 code 详情，不显示堆栈/路径。
- `aria-live`：落子被拒、连接失败用 assertive；普通回退/取消/信息性提示用 polite。

### 3.7 断线、重连与启动

| 场景 | UI 呈现 | 处理 | 文案 |
|---|---|---|---|
| 启动连接中 | 整窗/主区：品牌 + “正在连接引擎…”；不显示假棋盘；操作禁用 | 建立传输（Tauri stdio / 开发 WS）→ 发送 `hello`（第一条命令）→ 校验 `protocol_version` 主版本 → 能力/规则/引擎/模型/上限入库 → 自动 `new_game` | “正在连接引擎…” / “正在准备棋盘…” |
| `hello` 失败 / 版本不兼容 / 超时 | 错误卡 + [重试] [详情]；不进入棋盘 | 版本不匹配：展示 `details.supported_versions` 与客户端版本；连接错误：重试/查看诊断 | “无法连接引擎：{原因}。”；版本：“协议版本不兼容（客户端 1.x，服务端支持 {…}）。” |
| 连接中断（WS close/错误、sidecar 退出） | 覆盖层/顶部条：“与引擎的连接已断开，正在重连…”；棋盘保留但变暗锁定；按钮禁用；`aria-live=assertive` | 重连策略由壳/传输层决定（指数退避，有限次数）；重连成功 → 重新 `hello` → `get_state`；重连期间不发送命令 | “连接已断开，正在重连（第 n 次）…” |
| 重连成功且会话仍在 | 解除锁定；按 `get_state` 的 `phase` 恢复：`human_turn` 正常；`ai_thinking` 显示思考态（如有 `active_request_id` 可取消）；`ai_turn` 显示暂停态 [让 AI 继续走]；`game_over` 显示结果 | 不清空棋局；`hello` 结果可能更新能力/上限（重新应用）；旧版本/旧 request 事件丢弃 | toast：“已重新连接。” |
| 重连成功但会话已失效（`session_not_found` 或 `get_state` 失败） | 提示对局已不可恢复；若本地缓存了记录，[复盘上一局] 可用；否则 [开始新对局] | 不编造棋盘；重新自动/手动 `new_game`；清理所有派生状态 | “当前对局已失效（引擎可能已重启）。已缓存的棋谱仍可复盘。” |
| WebSocket 安全边界 | 开发模式标注“本机开发连接（无鉴权）”（仅开发构建可见） | P2 WS 仅 127.0.0.1、无 TLS/鉴权/Origin 校验；生产桌面走 stdio sidecar；UI 不出现/不保存任何 token | — |
| 应用退出/新局取消搜索 | 关闭前若 `ai_thinking`：先 `cancel`（若可等待）或直接关闭；壳负责回收 sidecar（stdin EOF → 排空后退出） | Tauri 关闭拦截：等待取消/短超时后结束子进程；不留下孤儿进程 | 无（系统关闭） |

### 3.8 文案总则

- 中文优先、短句、可操作；不使用“错误码轰炸”；技术详情折叠可复制（`code/request_id/原始 message`）。
- 状态标题用衬线（A 方向）；按钮动词开头（“让 AI 继续走”“按此落子”“忽略”“重试”“悔棋继续”）；不把同一动作叫多个名字。
- 已知服务端标识的本地化：`reason=five`→“五连”、`draw`+`draw_reason=full_board`→“满盘和棋”；`difficulty_id`: easy→“入门”、medium→“中级”、hard→“高级”（未知 id 用服务端 `display_name`）；`foul.reason_code`/`forbidden_points.reason_text` 优先用服务端 `reason_text`，已知 code 可本地化；`engine display_name`、`rule display_name`、`description` 直接用服务端文本（当前为中文）。
- 所有用户可见字符串外置到 i18n 资源（O9）；不在 Canvas 内画中文文案；错误/结果文案同时作为 `aria-live` 文本来源。

---

## 4. P3 范围评审：P3a vs P3b

> 依据决策 Q7（单机对弈 + 设置 + 悔棋 + 提示 + 基本棋谱/复盘）与 Q10（UI 不纳入 P0–P2 门禁；P3 自身验收以 E2E/手测为准）。以下为设计侧建议，排期由 Chief/前端确定。**P3 完整验收 = P3a + P3b**；先做 P3a 让主链路尽快可演示/可回归，再做 P3b。

### 4.1 P3a —— 2D 主链路最小可交付（建议立即启动）

**目标**：在冻结协议 v1 上跑通“打开即可下完一局”的 2D 主链路；所有显示来自真实协议数据，无示意数据。

- 启动与握手：`hello`（协议/能力/规则/引擎/模型/难度/limits/feature_flags 入库）→ 自动 `new_game`（O11）→ `state@1` 渲染；启动失败错误卡/重试。
- 主对弈：Canvas 2D 棋盘（geometry/cells/last_move/move_history/legal_moves）；悬停预落子（`human_turn` + `legal_moves` 含该点）；点击 `make_move`（`expected_version`、pending、失败回滚/对账）；`state` 权威渲染；新局/AI 先手。
- AI 流程：`ai_turn` 自动 `request_ai`（取消/错误后不自动）；思考卡（状态、用时、模拟、实际深度、nps、候选条——存在且能力允许才显示；`q` 仅详细）；取消 → 暂停态（让 AI 继续走/悔棋）；预算耗尽正常落子、不报错；`outcome=error` → 暂停 + 重试；`fallback_used` → 顶栏/首次提示；`state`/`search_finished`/`move_made` 顺序与 G7。
- 终局：`state.result` / `game_over` 幂等 → 胜/和、`winning_cells` 高亮（capability `winning_cells`）、`reason` 未知值降级、`foul` 预留渲染（插件上线后自动可用）；结果卡（再来一局/新对局；复盘入口按 P3a 是否包含 `record` 决定——建议 P3a 可先显示但只做最小“读取当前记录”透传，完整复盘放 P3b）。
- 新对局与设置：规则来自 hello（`config_schema` 渲染字段、`presets/default_config`、`overline_win` 示例）；执子（human/ai、执黑/执白/随机、AI 先手）；难度（hello 实际列表 + 本地化已知 id）；高级参数（时间/模拟/最大深度/线程/候选数/引擎选项；范围来自 `hello.limits` 与 `option_schema`；显式覆盖预设；越界字段级错误）；模型/引擎列表来自 hello（不可用显示原因；classic 下“模型”仅展示并说明回退）；所有“对弈设置”在 `new_game` 生效；有落子时确认。
- 基础健壮性：启动/连接失败错误卡；断线提示 + 重连 `hello→get_state` 基础；`session_not_found` 提示；未知事件/字段忽略；旧版本事件过滤。
- 视觉/实现：选定方向的 CSS 变量 + Canvas theme（v0.1 §4 / tokens 文件）；焦点/对比度基础；中文字体回退（O8）；`prefers-reduced-motion` 基础；不引入 3D。
- **明确不做**：悔棋、提示、完整复盘/缓存上一局、完整 a11y 包、深色/音效/内置字体、Tauri/Electron 打包（壳可并行 spike）、3D、实时分析。

**P3a 建议验收（设计侧）**

1. 真实 `five_server`（stdio 或 WS）下：启动 → 自动新局 → 执黑完整下一局到终局 → 结果卡显示正确胜因/胜线 → “再来一局” → 换成执白（AI 先手）再开一局 → 设置里改难度/时间并验证下次思考的 `effective_search` 与界面一致。
2. 取消：AI 思考中取消 → 停在“AI 思考已取消”→ “让 AI 继续走”恢复 → 不出现迟到落子；连续取消/继续 3 次无状态错乱。
3. 错误/异常：注入 `version_conflict`/`search_in_progress`/`outcome=error`/断线后重连，界面文案与会话恢复符合 §3.6–3.7。
4. 协议校验：全程 raw 消息通过 canonical schema 校验（0 invalid），无未知事件错误/未处理拒绝。
5. 自动化 E2E（Playwright 或等价无依赖 CDP 脚本）覆盖上述主路径；Chrome 1440×900 与 1100×760 截图；无假数据（界面无“胜率 71%”等示意值）。

**P3a 依赖**

| 依赖 | 状态（前端预研实测，2026-12-27） | P3a 需要 |
|---|---|---|
| 协议 v1 / schema 1.0.1 | 冻结；sha `805bc128…fca634`；前端消费端 v0.4 的 client/mock/canonical 快照在 `_team/reports/five-p2-frontend/` | 直接消费 schema；P3 工程复制/移植协议客户端（不重写规则） |
| `five_server` | P2 本机已构建 `five/out/p2/bin/five_server.exe`；stdio 与 WS（仅 Windows）可用 | 开发用 stdio/WS；壳打包时作为 sidecar |
| Node / npm / pnpm | v24.13.1 / 11.8.0 / 12.29.0（可用） | 建 `five/web/`（Vite+TS+Canvas 2D）；需经批准安装 devDependencies（vite、typescript、vitest 等） |
| Chrome / Edge | Chrome 159、Edge 159（WebView2 159 已装） | 开发/headless 验证（Chrome；Edge headless 已知退出 1002） |
| Playwright | **未安装** | 需经批准安装 `@playwright/test`（优先 `channel: chrome/msedge`，尽量不下载浏览器）——或先用既定无依赖 CDP 脚本兜底 |
| Rust/Tauri | **未安装**（rustc/cargo/rustup 均无）；MSVC/Windows SDK/WebView2 已就绪 | P3a 不阻塞（浏览器开发）；壳在 P3b 或并行 spike，需 O15 批准 |
| 设计决策 | O1/O5/O6(可 B 简化)/O8(方向)/O9/O11/O12/O14/O15 | 开工前拍板（§0） |

### 4.2 P3b —— 完整 P3 功能（P3a 之后）

- 悔棋（G3 全语义）：默认（AI 已回应 2 手 / 未回应 1 手）、显式 `plies`、思考中 `superseded`（若 O6=A）、终局后悔棋（若 O6=A）、`no_human_move`/`ply_count`、响应 `state` 与同版本事件去重、失败对账。
- 提示（hint）：请求/取消/结果/按此落子/忽略/被落子 `superseded`/错误与空结果；与 AI 搜索互斥（`search_in_progress`）。
- 复盘：`get_record` 录制数据回放（当前会话 + 切新局前缓存上一局）、棋谱/手数/结果/信息（规则、引擎、模型、`search_stats`、AI 着法录制 trace）；不做实时分析（O14）；可选导出 JSON（客户端）。
- 完整状态与文案：§3.2–3.7 全表；所有错误码映射；回退提示；断线重连/会话失效；`new_game` 确认；能力开关（hint/undo/record/thinking_candidates/search_stats/legal_moves/winning_cells）。
- 可访问性完整包：键盘全流程（Tab 顺序、棋盘 roving 光标/方向键/Enter、Esc、U/H、复盘的 ←/→/Home/End）；Canvas 的 DOM 镜像（225 个交点按钮 + aria-label + 焦点框）；`aria-live` 播报（思考开始/落子/终局/错误，不逐次播报进度）；对比度复核；不依赖颜色；`prefers-reduced-motion`；模态 `inert`/focus trap；Windows 125%/150%/200% 缩放实测；按钮命中区域。
- 视觉/主题：深色「夜弈」（若 O2）、音效（若 O3）、按方向内置字体子集（若 O8）、`通用与外观` 设置（本地持久化）；
- i18n-ready：所有字符串外置、已知服务端 id/reason/code 本地化、未知回退；
- 桌面壳：Tauri（需装 Rust，D: 路径）或 Electron 备选；stdio sidecar 启停/EOF 退出/异常退出处理；系统标题栏（O12）；打包产物与体积/冷启动/内存记录；WebView2 内 Canvas/字体/交互实测；旧 Qt/GDI 退役说明。
- E2E/回归：协议 schema 校验零违规；Playwright（或等价）覆盖全部状态；mock/录制回放测试；截图基准（A/B/C 三方向仅在方向确定后保留一套）。
- 明确不做：在线对战/账号/排行榜/观战/远程 AI；移动端；主题商店/自定义皮肤；对局中改规则生效；开局阶段 UI；3D（O13）；实时分析（O14）；多局服务端历史；训练数据全根 visits。

**P3b 建议验收**：以上功能逐项 + a11y 清单 + 目标机（Windows 10/11 + WebView2 或 Electron）安装运行（非仅浏览器）+ 包体/冷启动/内存记录 + 录制协议/mock 回放与 E2E 全绿。

### 4.3 关键依赖与环境（依据前端预研报告实测，未在本轮重装）

| 项 | 实测（`_team/reports/five-frontend-prefeasibility/01-…md`） | 对 P3 的影响 |
|---|---|---|
| Node / npm / pnpm | Node **v24.13.1**、npm 11.8.0、pnpm 12.29.0 可用 | 建 `five/web/`（Vite + TS + Canvas 2D）无障碍（具体版本 P3 锁定） |
| Chrome / Edge / WebView2 | Chrome 159、Edge 159、WebView2 Runtime **159.0.4402.78 已装** | Tauri 运行前提满足；开发/headless 用 Chrome；WebView2 内实际渲染仍需 P3 实测 |
| MSVC / Windows SDK | VS BuildTools 18、MSVC 14.44/14.50、SDK 10.0.26100 已就绪 | Tauri 编译前提满足 |
| Rust 工具链 | **rustc / cargo / rustup 均未安装**；C: 仅 ~13.4 GB | Tauri 需先获批安装（建议 `CARGO_HOME`/`RUSTUP_HOME` 放 D:）；未装前用 Electron 或浏览器开发；安装属改环境，须用户/Chief 同意 |
| Playwright | **未安装** | P3b E2E 需获批安装；可先复用无依赖 CDP/Chrome headless 方案 |
| Electron | 未安装 | 仅作 Tauri 失败/不批准时的备选（下载约百 MB 级、打包 ~100 MB+、内存更高） |
| 字体 | 本机有 Noto Serif/Sans SC；目标机不保证 | O8；A 方向标题字体影响观感一致性 |
| 协议/前端资产 | schema 1.0.1 + 消费端 client/mock/canonical + 真实 live 证据已就绪 | P3 不需重做协议客户端设计；复制/移植并只通过协议访问引擎 |
| `five_server.exe` | P2 本机产物 `five/out/p2/bin/five_server.exe`（sha `741abd9f…b3f2f`，512,000 B） | 开发与壳 sidecar 依赖；发布/构建路径由前端/壳在 P3b 确认 |
| 3D | 无模型/材质；本机 Intel 核显 | 仅 P3 后评估（§5） |

**风险提示**：`five/web/` 是新建 Node 工程（不是 CMake）；P3 安装任何 npm devDependencies、Rust、Electron、Playwright 或字体都需经 Chief/用户同意（沿用 RND-PROCESS “引入新依赖先说明理由并同意”）；本轮未安装任何东西。

---

## 5. 3D 可选评估：成本 / 收益 / 触发条件（O13）

> 结论：**P3 不做 3D**；P3 验收后先做 1–2 天技术 spike，再决定是否立项。3D 只是 UI 内部可选渲染（决策记录 Q2 / B.4.4-1），不影响协议、规则、搜索与 P3 验收。以下为**粗估与假设**，需 spike 实测校准。

| 维度 | 评估 |
|---|---|
| **收益** | 材质/光影/镜头提升“棋具”质感与产品记忆点；契合用户对 3D 建模/调显卡的兴趣；可作为 P3 之后的发布亮点与差异化；对 3D 可沿用 A 方向的木盘/云子/柔光语言。**不带来**棋力/协议/规则价值，只影响表现层 |
| **直接成本（粗估）** | 技术 spike **1–2 人日**（WebView2 内加载 Three.js，程序化或占位木盘+石子，15×15 网格/225 交点，落子/末手/候选/胜线标记，拾取与键盘光标，2D↔3D 切换，帧率/内存/包体记录，详见下）；3D Renderer MVP **8–15 人日**（材质/光照/阴影、相机预设、动画、降级与开关、a11y 镜像复用、2D/3D 一致性测试）；打磨 **10–20 人日**（PBR 材质、后期/辉光、镜头演出、性能自适应、跨 GPU 测试）；资产 **3–10 人日**（可选 glTF 模型/纹理/HDRI + 许可整理）。假设：1 名熟悉 Three.js 的前端，非美术外包；熟悉度低时上浮 50%+ |
| **持续成本** | 包体增加粗估 **+5–20 MB**（模型/纹理/HDRI，取决于是否程序化）；首次加载/初始化成本；WebView2/核显/独显兼容与降级维护；3D 专属 E2E/截图/性能基准；未来 Linux 移植再评估 |
| **风险** | WebView2 与 Chrome 渲染差异；核显帧率/耗电（阴影/后期）；高分屏/缩放；WebGL 不可用/驱动异常需回退 2D；3D 画布的无障碍必须继续依赖 DOM 镜像（键盘/读屏不能退化）；资产许可与包体超预算；3D 容易“范围溢出”拖累 P3b |
| **触发条件（全部满足才启动正式 3D）** | ① P3（2D，至少 P3a）验收通过并被用户接受；② 用户明确批准 3D 范围与资源；③ 1–2 天 spike 达标：目标机 WebView2 内目标 GPU 60fps / 集成显卡 ≥30fps（落子/动画时）、空闲不持续渲染、内存/包体在预算内；④ `BoardRenderer`/ViewModel 抽象已落地且 2D↔3D 一键回退不丢状态；⑤ 资产许可清晰 |
| **建议** | P3 不纳入；P3 验收后按上述 spike 再决定 O13。若用户把 3D 当核心卖点，可在 **P3b 并行做 spike**（不影响 P3b 范围/验收），正式 3D 排到 P3 之后；**不要为 3D 改动协议/规则/状态机** |

**最小 3D spike 计划（建议 2 天，仅 P3 后执行）**：
- Day 1：搭最小 Three.js 场景（Vite 工程内独立路由/开关），加载程序化或占位木盘 + 黑白子 + 柔光；渲染一个固定 15×15 局面（与 2D 同一 ViewModel）；在 Chrome 与 WebView2 内跑通。
- Day 2：落子动画、末手/候选/胜线 3D 标记、交点的鼠标/键盘光标映射、2D↔3D 切换与 WebGL 不可用降级；记录 Chrome/WebView2 下帧率、内存、首屏时间、包体增量（三档 GPU：本机核显 + 若有独显）；出一页 go/no-go 结果。
- Spike 不进入 P3 验收、不改变协议/依赖；若 spike 失败或帧率/包体不达标，保持 2D。

---

## 6. 验证与证据（本版实际做过什么）

**本版是设计评审包，不包含 five 实现代码**；已实际运行的验证如下（只读/静态）：

| 验证 | 命令/方式 | 结果 |
|---|---|---|
| 冻结 schema 哈希与一致性 | `Get-FileHash` 对比 `five/protocol/schema/v1/protocol.schema.json` 与消费端 canonical 快照 | 两者 sha256 均为 `805bc128b01c96f62f368f4dac92c69e4cd895eeb7b363ef289b60c343fca634`，74,437 B，一致 |
| canonical fixtures 有效性 | `node protocol/validate-fixtures.mjs`（five，只读） | `SUMMARY valid=48 goldenLines=48 invalid=25 passed=75 failed=0` |
| UI 依赖字段存在性（schema 断言） | Node 脚本读取 schema 检查 §2.1 引用的定义/必填/枚举/上限字段 | 28 项检查 `FAIL=0`（`$defs=76`、顶层 `anyOf=31`） |
| 实际 `hello`/事件/终局字段 | 只读核对前端 live 结果 `results/live-A-with-schema-raw.ndjson` | capabilities 7 项；difficulties easy/medium/hard；limits 如上；终局 `reason=five` + 5 个 `winning_cells`；取消/思考中 undo/响应 state 等与文档一致；`cells[112]="black"`（行主序） |
| 协议文档与消费端结论 | 阅读 `protocol-v1.md`、`search-and-difficulty.md`、前端 v0.4、integration-report、P2 README | 与 §2 一致；识别 1 处文档未单列的 AI 错误事件顺序（已在 §2.1 标注，UI 容忍两种） |
| v0.2 产物完整性 | 文件存在/链接检查、评审看板 Chrome headless 截图与运行检查、状态机图 SVG 渲染检查 | 见 `README.md` 的验证记录与 `screenshots/p3-review-board-v0.2.png` |

**未验证 / 不属于本版**：P3 实现代码、真实前端工程、Tauri/Electron 壳、WebView2 内实际页面、Playwright E2E、读屏（NVDA）实测、Windows 缩放 125%/150%、3D spike、性能基准——均为 P3 实现/验收事项；本版未安装任何依赖、未改 five 实现/协议/规则、未 push。

---

## 7. 下一步

1. **用户拍板**（§0）：O1 方向、O14 复盘不做实时分析、O15 P3a 先行与 Rust/Tauri 资源、O11 启动、O6 悔棋入口、O5 取消暂停 UX、O8 字体、O12 标题栏；其余 O2/O3/O4/O7/O9/O10/O13/O16 可在 P3 进行中定。
2. 拍板后设计侧（UX/视觉）：令牌升 v1.0（A 的 CSS 变量 + Canvas theme + 深色派生按 O2）、组件清单（按钮/输入/分段/卡片/标签/对话框/棋盘标记/错误条/思考卡/提示卡/复盘面板）、三方向原型按选定方向收敛为一套可交付组件规范；把 v0.1 原型里 §2.4 的修正项落到 CSS/组件/文案。
3. 前端按 §4 P3a→P3b 建 `five/web/`（Vite + TS + Canvas 2D），复用消费端 v0.4 的协议客户端/schema/canonical；先以 mock/录制协议跑 2D 状态机，再接真实 `five_server`；E2E 与 schema 校验纳入 P3 验收。
4. 与 C++ 系统/前端对齐 1 个文档空白点：AI 搜索 `outcome=error` 后的事件顺序（当前实现会补发 `state(ai_turn)`；`protocol-v1.md` 未单列）——UI 已按“容忍两种”设计，建议 P3 开工时补文档/测试确认。
5. 3D 等 P3 验收后按 §5 触发条件 spike（O13）。

---

## 附录 A · 交付物与参考

| 文件/目录 | 说明 |
|---|---|
| `docs/design/five-p3-design-review-v0.2.md` | 本文档（P3 设计评审包 v0.2） |
| `docs/design/mockups/p3-review-board-v0.2.html` | **P3 评审看板**（单文件、无外部依赖；A 方向风格；含待拍板清单、状态与文案卡、I1–I10 对齐、P3a/P3b、3D 评估） |
| `docs/design/diagrams/p3-state-machine-v0.2.svg` | 状态机关键图（协议 v1 对齐） |
| `docs/design/screenshots/p3-review-board-v0.2*.png` | 评审看板截图：顶部（1440×1000）、整页（1440×9303）与分节 flow / states / coverage / scope / 3d（Chrome headless / CDP 渲染） |
| `docs/design/screenshots/p3-state-machine-v0.2.png` | 状态机关键图 PNG 版（1280×820） |
| `docs/design/five-ui-direction-v0.1.md`、`mockups/direction-*.html`、`screenshots/*` | v0.1 三方向原型与截图（视觉评审继续使用；数据为示意，协议对齐以本版为准） |
| `docs/design/tokens.recommended.v0.1.json`、`mockups/_src/`、`README.md` | 令牌草案、原型生成源/自检、目录导览（README 增加 v0.2 入口） |
| `five/docs/p2-service-protocol/{protocol-v1.md,README.md,search-and-difficulty.md}` | 冻结协议说明（只读引用） |
| `five/protocol/schema/v1/protocol.schema.json` | canonical schema 1.0.1（sha `805bc128…`） |
| `_team/reports/five-p2-frontend/` | 消费端需求 v0.4、联调/验收与 live 证据 |
| `_team/reports/five-frontend-prefeasibility/01-environment-and-shell-feasibility.md` | 环境/壳可行性实测（Tauri/Electron/工具链） |
| `_team/reports/five-p2/`、`_team/reports/five-p2-qa/` | C++ 交付说明与 QA 复核（本次只读参考） |

> 本轮未修改 five 的协议/实现/规则或 v0.1 文件（仅更新 README 索引并新增 v0.2 文件）；`docs/design/` 在 `chore/p0-baseline` 工作区仍为未跟踪状态，未提交、未 push。
