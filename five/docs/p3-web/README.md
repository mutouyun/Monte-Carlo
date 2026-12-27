# P3a Web 前端 · M5a 收尾说明

> 分支：`feat/p3-web`（本地提交，不 push/不合并）；`five-web 0.4.0`。
> 当前阶段：P3a M3–M4 已在 QA Stage 2 通过（对象 `7d22271`，独立 E2E 158/0、UX 走查 233/233）；本文件对应 **Stage 3 / M5a 收尾** 后的最终前端实现。
> 完整使用手册、干净检出/演示步骤、截图与 QA 入口见 [`five/web/README.md`](../../web/README.md)；证据与提交清单见 `_team/reports/five-p3-web/p3a-m5a-report.md`。

## 1. M5a 关闭/处理项

| 项 | 状态 | 实现/说明 |
|---|---|---|
| M1 默认 medium（threads=2）无实时思考进度 | 已修复（C++） | C++ `fix/m1-progress` `df183de`（多线程聚合 progress，约 100ms 节流）已 cherry-pick 为 `c0fed2d`；前端 E2E 验证默认 medium 收到 7 次进度、候选 5 条、线程 2；`thinking` 标准视图与候选环持续更新 |
| M2 模型行显示注册表+内部错误码 | 已修复 | `effectiveModelLabels` 只读取本局 `players.*.search` 的 `model_id`/`evaluator_id`；classic-mcts 无模型时整行隐藏；不再出现 `nn-preview`/`model_not_found`/“不可用”；新增单测与 E2E 断言 |
| N1 终局主按钮层级 | 已修复 | “再来一局”在终局为 accent primary；“悔棋”始终 outline/次按钮；普通回合/思考中不强调悔棋；E2E 断言 `newGamePrimary`/`undoPrimary` |
| N2/O4 思考信息级别 | 已按推荐实现 | 默认标准：用时/模拟数/深度/NPS/候选；`详细信息` 折叠区：线程/节点/评估/种子/引擎/候选 Q/分数/停止原因；Q 绝不称胜率；搜索卡、提示卡一致 |
| N5 开发元信息清理 | 已修复 | 顶栏仅显示连接状态（正在连接…/已连接/未连接）；设置不显示主题 id/版本/scheme；皮肤选项只有中文名与“浅色/深色 · 默认”；`package.json`、`package-lock.json`、`CLIENT_INFO`、协议客户端默认版本统一 `0.4.0` |
| 网关 `--eof-grace-ms 0` | 已启用 | 默认 sidecar 参数 `--transport stdio --eof-grace-ms 0`；保留 6s 强制回收兜底；网关测试/E2E 复跑通过 |
| 旧 M0–M2 `browser_smoke.mjs` | 由 QA 归档/停用 | 该脚本在 QA 报告目录（`_team/reports/five-p3a-qa/scripts/`），不是前端代码；当前浏览器门禁为 `npm run smoke` 与 `npm run smoke:faults`。前端未改他人报告脚本，请 QA 在 Stage 3 归档旧脚本 |
| A7 glyph 首帧零闪 | 可选，未做 | 主题色/纹理/pattern 已首帧预置；B/C 刷新时品牌 glyph 仍在 JS 启动后替换（极短可能先显示“五”），记入已知限制 |
| M5a E2E 补齐 | 已实现 | 真实引擎：M1 进度、AI 先手、白方胜、提示取消/按此落子、黑胜、终局/思考中/普通悔棋、复盘、断线镜像、错误态、焦点环/aria-live/reduced-motion；fake sidecar：`version_conflict`→get_state 对账、AI `outcome=error`→手动重试、满盘和棋（canonical 5×5 fixture）、200 子长局 + 高频候选 |
| 性能 | 已优化/测量 | 渲染器缓存静态层（材质/网格/棋子/末手等），候选/提示/悬浮仅重绘动态层；200 子长局 headless 就绪约 0.5–2.4s；80 次 40Hz thinking 下 81 次 DOM 更新、候选 5、long task 3 次（共享主机软件渲染观测） |

## 2. 结构与边界

- 前端仍只经协议 v1 访问引擎，不复制规则；协议/schema 1.0.1 未改；无新依赖（仅 `ws`、`vite`、`typescript`）。
- 安装/运行/手动演示/无 token 错误态/安全模型（127.0.0.1、Origin/token/cookie/CSP/无 CORS、单 WS 单 sidecar、token 不落日志/存储/UI）以 [`five/web/README.md`](../../web/README.md) 为准。
- 干净检出需 Node >=24、网络安装 npm 依赖、系统 Chrome（E2E），并用 `five/scripts/build.ps1 -Preset p2-release` 构建 `five_server.exe`（或 `FIVE_SERVER_BIN` 指向当前源码二进制）。
- 故障/和棋/性能场景的 fake sidecar 仅测试用，payload 来自 canonical fixtures；不参与 `npm run local`，不是游戏规则实现。
- 测试：`npm test` 现为 **32 项**（protocol 5 / theme 9 / render 4 / settings 5 / text 5 / gateway 4）；`npm run smoke` 19 张 + `npm run smoke:faults` 3 张 `p3a-*` 截图。最终验证日志与 QA 入口见 `five/web/README.md` 与 M5a 报告。

## 3. 仍待独立验收/后续

- QA/发布在 M5a 最终 HEAD 重跑 Stage 3 门禁（含 M1/M2/N1/N2/N5、新 E2E、当前 32 单测、网关回收、干净构建与依赖/主题/协议不变量）并给出最终 P3a PASS。
- UX/视觉在最终 HEAD 重跑最终走查（含 1440/1100/1024 视口、DPR2 抽查、A/B/C 关键状态与最终评审图），确认 M1/M2/N1/N2/N5 关闭。
- 后续（P3b/P3c）：完整读屏/系统缩放/Edge/WebView2、Tauri/Electron、3D、主题包/导入、`analyze` 实时分析（若协议后续支持）、棋谱导出/多窗口。A7 glyph 首帧零闪为可选优化。
- 未 push/未合并；`five/docs/design/`、`five/docs/architecture/` 未跟踪、未 `git add`；push/合并/归档需用户或 Chief 单独批准。
