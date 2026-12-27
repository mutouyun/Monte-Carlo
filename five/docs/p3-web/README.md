# P3a Web 前端 · M3–M4 可玩界面说明

> 分支：`feat/p3-web`（从 P2 交付头 `09e1e1a` 切出；本地提交，不 push/不合并）。
> 范围：P3a M0–M2 底座 + **M3–M4 可玩界面**：真实落子（鼠标/键盘/225 点可访问镜像）、显式 AI 驱动/思考/取消/继续、G3 悔棋、提示、设置（规则/难度/高级搜索参数/皮肤）、基础复盘、三套皮肤、错误/断线/重连提示与 Chrome/CDP E2E。
> 使用手册、启动选项、QA 入口和完整限制见 [`five/web/README.md`](../../web/README.md)；阶段交付、证据与截图见 `_team/reports/five-p3-web/p3a-m3m4-report.md`。

## 1. 结构

```text
five/web/
├─ gateway/local-gateway.mjs   # 127.0.0.1 静态服务 + 同源 /ws + Origin/token/cookie + stdio sidecar
├─ src/
│  ├─ main.ts / app.ts          # 启动入口；对局状态机、协议事件、设置、提示、悔棋、复盘、错误/断线
│  ├─ a11y/board-mirror.ts      # 225 个落点按钮（roving tabindex、方向键、aria-label、指针命中）
│  ├─ game/settings.ts          # hello/limits/rule config_schema 驱动的 GameSpec 构造与校验
│  ├─ ui/text.ts                # 坐标、结果、错误码、搜索统计等文案格式化
│  ├─ protocol/                 # canonical schema 1.0.1 生成类型/内嵌 schema + 校验器 + GameClient
│  ├─ transport/                # 同源 WS、fragment token、HttpOnly cookie 重连、内存传输（测试）
│  ├─ theme/                    # ThemeRegistry、CSS 变量/CanvasTheme、font-role、brand-mark、持久化
│  ├─ render/                   # 几何（15 路 5 星位）、显示模型/复盘模型、Canvas 绘制器
│  └─ styles/app.css            # 仅消费 --five-* 变量；背景程序化纹理；对话框/棋盘/复盘样式
├─ tools/smoke-browser.mjs      # Chrome/CDP E2E（真实网关 + 真实 five_server，零 Playwright）
├─ tests/                       # node:test 31 项（协议/主题/渲染/设置/文案/网关）
└─ README.md                    # 安装/运行/功能/QA/限制
```

## 2. 关键决策

- **只经协议访问引擎**：`hello → 自动 new_game → state` 是唯一数据来源；落子/合法点/禁手/胜负/胜线/统计/记录全部来自 `StateSnapshot`、`SearchFinishedPayload`、`GameRecord` 等协议数据。UI 不计算规则、不乐观落子、不本地判胜；`GameClient` 仍按 session/state_version/request_id 过滤旧消息。
- **本地形态与安全**：P3a 不安装 Rust/Tauri/Electron；Node 网关只绑 `127.0.0.1`，提供静态 dist 与同源 `/ws`；Host/Origin/路径/子协议精确校验、CSP、无 CORS、路径穿越防护、每次启动随机 token、token 只经 fragment → 内存 → WS 子协议且不入日志/存储/UI。token 握手成功后下发不透明 HttpOnly session cookie 用于刷新重连（不是 token，仅网关内存映射）；每一个 WS 对应一个 `five_server --transport stdio` sidecar，关闭/崩溃/网关退出回收；单活动 WS。刷新/重新连接会启动新 sidecar/新会话并回到默认新局，旧局不恢复；断线时界面保留棋盘并显示锁定层说明。
- **对局状态**：显式 `request_ai`，不自动重试；`ai_thinking` 思考卡显示真实 `thinking` 字段（在事件到达前显示本地等待时间），取消 → 暂停在 `ai_turn` 不落子；可「让 AI 继续走」或悔棋；`outcome=completed` 正常落子/终局，`outcome=error` 暂停 + 本地化错误 + 手动重试，缺 state 时 `get_state` 对账。`game_over` 以 `state.result` 为权威（含和棋/五连/胜线/禁手结果）。
- **悔棋（G3 默认）**：只调用 `undo()`（不显式 `plies`）；服务端取消活动搜索（`superseded`）后返回完整 `state`；`ai_thinking` 中允许直接悔棋；终局可悔；无人类着法时按钮禁用并本地化提示；`applied_plies`/`UndoData.state` 按客户端版本去重采用。
- **提示**：`request_hint` 不改 `state_version`、不落子；支持取消/忽略/按此落子；提示搜索与 AI 思考互斥由相位与按钮状态控制；`analyze` 不支持时不显示分析入口，复盘说明「实时分析未启用」。
- **设置**：规则下拉来自 `hello.rules`，规则字段由 `config_schema` 动态渲染（当前 `overline_win`）；难度/引擎/模型/limits 全部读 hello；我执黑/白/双人；高级搜索参数可覆盖且在提交前按 `hello.limits` 校验，留空使用难度默认；所有对局设置在下一次 `new_game` 生效，有落子时确认；不静默截断，服务端错误再提示。P3a 不调用 `set_options`。
- **皮肤**：入口在「设置 → 通用与外观 → 皮肤」（A/B/C 单选、即时生效、`localStorage["five.theme_id"]`、未知/损坏回退 A、首帧前由 `theme-boot.js` 应用）；换肤不发协议、不改 session/state_version、不中断搜索；只有品牌标记 glyph 与皮肤选择器自身名称可随皮肤变化，`document.title` 固定 `five · 五子棋`。CSS 变量与 CanvasTheme 同源；`CanvasTheme` 携带 `surfaceRaised`（胜线 HALO）与 `motion`。
- **视觉/UX 对齐**：15 路 5 星位；三套程序化背景纹理；末手点+环、候选环+序号、提示环+光晕、胜线/五子环/端点 HALO、禁手 × + 文本原因；白子 `stroke` 最小线宽、C 黑子 `rim` 360° + `edgeLight` 0.05π→0.95π 渐变弧；字体 role（serif→display 等）映射；背景纹理/标题/图标随主题变量。
- **可访问性基础**：225 个可落点按钮（roving tabindex；方向键/ Home/End；Enter/Space 激活；`aria-label` 含坐标/棋子/可落性/末手/禁手原因）；鼠标点击同一图层；全局焦点环双环；`aria-live` 状态/警告；模态框原生 `<dialog>` + 确认/关闭按钮；`prefers-reduced-motion` 折叠动效与落子动画；快捷键 `U` 悔棋、`H` 提示、`Esc` 取消思考/提示（无模态框且非输入控件时）。
- **复盘**：仅 `hello.capabilities` 含 `record` 时显示；`get_record` 当前会话；只读回放步骤 0..N、棋谱列表、逐手详情（AI 录制的 `visits` 候选、`root_value` Q、`simulations`、`elapsed_ms`、`search_stats` 真实字段；人类无 trace）；上一步/下一步/首尾/←→/Home/End；不做实时分析。新局前在内存尽力缓存上一局，空的新局默认显示上一局并可切回本局/上一局。

## 3. 验证入口（QA/发布）

```powershell
cd D:\Develop\github\Monte-Carlo\five\web
npm ci
npm run check:protocol
npm run check:themes
npm run typecheck
npm test
npm run build
npm run smoke
```

- `npm test`：31 项 Node 测试（协议 fixtures 48/25/48、GameClient 过滤/搜索/undo/错误；主题 schema/hash/回退/持久化/首帧脚本/固定标题/glyph/字体 role；15 路 5 星位与回放/候选模型；设置构造/校验/limits/执白/双人；文案/错误/统计；网关安全与真实 `five_server` hello/new_game/崩溃回收）。
- `npm run smoke`：E2E 覆盖初始 A、设置内三皮肤切换与持久化、cookie 重载、设置校验、键盘/鼠标落子、AI 思考/取消/恢复、思考中换肤不中断搜索、正常/思考中/终局悔棋、提示取消/结果/按此落子、复盘（AI trace、上一局）、双人九手五连终局、AI 先手（我执白）、三皮肤终局与 1100×760 紧凑视口、侧车被杀 → 断线锁定 → 重新连接、无 token/无 cookie 错误态三皮肤与按钮可读性、token 卫生；截图在 `_team/reports/five-p3-web/screenshots/p3a-*.png`。
- 手动演示：`npm run local`（自动打开浏览器）或 `--no-open`（仅自动化/调试，不打印 token）；操作步骤见 `five/web/README.md` 的 QA 清单。

## 4. 边界与已知限制

- P3a 不包含实时分析（`analyze`）、开局/禁手规则插件（服务端当前仅 freestyle-gomoku）、音效、Tauri/Electron 打包、3D、完整读屏/系统缩放验收；这些在 P3b/P3c 或后续阶段。
- 仅本机 Chrome 159 headless/CDP（DPR=1、1440×900、1100×760）实跑；Edge/WebView2、其他 DPR/缩放、NVDA 未验证。`npm run local` 自动弹出默认浏览器未在无人值守环境验证（页面/网关/sidecar 由 smoke 验证）。
- 上一局复盘缓存仅内存；刷新/重连/关页即丢。无本地存储的棋谱导出。
- 主题 glyph 首帧可能极短显示静态「五」（UX 已记录非阻塞）；主题色/纹理首帧已应用。
- 主题/协议源更新后需分别 `npm run sync:themes` / `npm run sync:protocol` 并复跑测试/smoke；`check:*` 会检测漂移。`docs/design` 与 `docs/architecture` 未跟踪、未 `git add`。
- 网关仅回环 HTTP/WS（无 TLS），单活动 WS，无多窗口共享；断线重连是新局，不恢复旧局；cookie 语义已由 QA 安全复核记录。
- 服务端分支历史含 `d1a2cea`（可选 `--eof-grace-ms`），网关仍用 stdio EOF 排空 + 6s 强制回收；是否采用由 P3/P4 合并协调。
