# five web · P3a M3–M4 本地可玩界面

> 分支：`feat/p3-web`（从 P2 交付头 `09e1e1a` 切出；本地分支，不 push/不合并）。
> 阶段范围：**P3a M3–M4**——在 M0–M2 底座之上完成本地可玩 2D 界面：Canvas 完整棋盘/标记/动效、真实落子（鼠标 + 键盘 + 225 点可访问镜像）、显式 AI 驱动/思考进度/取消/继续、G3 悔棋、提示、三套皮肤、设置、基础复盘、错误/断线/重连提示与 Chrome/CDP E2E。
> 所有对局/棋力/合法点/胜负/禁手/搜索统计均来自协议 v1（canonical schema 1.0.1）；UI 只消费协议，不复制规则，不显示假数据。P3a 不做实时分析、3D、Tauri/Electron 壳与多窗口共享（见"已知限制"）。

## 目录

```text
five/web/
├─ package.json / package-lock.json / tsconfig.json / vite.config.ts / index.html
├─ gateway/local-gateway.mjs      # 本地 HTTP + 同源 WS + stdio 行转发 + 安全/生命周期
├─ tools/
│  ├─ sync-protocol.mjs           # canonical schema 1.0.1 -> TS 类型 + 内嵌运行时 schema
│  ├─ sync-themes.mjs             # UX Theme v1 -> web 内主题副本 + 生成 CSS 变量表 + 首帧 boot
│  └─ smoke-browser.mjs           # Chrome/CDP 真实引擎 E2E（零 Playwright 依赖）
├─ src/
│  ├─ main.ts                     # 仅启动 app.ts
│  ├─ app.ts                      # 页面状态机：对局/AI/取消/悔棋/提示/复盘/设置/错误/断线
│  ├─ a11y/board-mirror.ts        # 225 个真实落点按钮（roving tabindex + 方向键 + Enter）
│  ├─ game/settings.ts            # hello/limits/rule schema 驱动的设置模型与 GameSpec 构造
│  ├─ ui/text.ts                  # 本地化文案、坐标、结果、错误码与统计字段格式化
│  ├─ protocol/                   # generated/（协议类型+schema）、validate-schema.ts、client.ts
│  ├─ transport/                  # WebSocketTransport（同源 WS + 片段 token + cookie 重连）、memory、token bootstrap
│  ├─ theme/                      # contract.ts、theme-registry.ts、canvas-theme.ts、font-role.ts、brand-mark.ts、persistence、theme-controller
│  │  ├─ themes/                  # 从 five/docs/design/themes 复制的三套 1.1.0 JSON + schema + manifest（含 sha256）
│  │  └─ *.generated.ts           # 自动生成，勿手改
│  ├─ render/                     # geometry.ts、board-model.ts、board-renderer.ts（棋子/末手/候选/提示/胜线/禁手/动效）
│  ├─ styles/app.css              # 只使用 --five-* CSS 变量，无硬编码颜色
│  └─ vite-env.d.ts
├─ public/theme-boot.js           # 生成的阻塞式首帧前主题脚本
├─ tests/                         # node:test（31 项：协议/fixtures、主题、渲染模型、设置、文案、网关安全/生命周期）
└─ dist/                          # 构建产物（gitignore）
```

## 环境与依赖（已批准安装，本地 `five/web/node_modules`）

- Node **24.13.1**、npm 11.8.0、Chrome 159（`C:\Program Files\Google\Chrome\Application\chrome.exe`）；`five_server.exe` 默认沿用 P2 产物（`../out/p2/bin/five_server.exe`；`--server`/`FIVE_SERVER_BIN` 可覆盖）。
- `package.json` 锁定的直接依赖（`package-lock.json` 已提交）：
  - 运行时：`ws@8.23.4`（仅本地网关 Node 侧使用，不进浏览器 bundle）
  - 开发：`vite@8.4.6`、`typescript@7.1.2`
- 没有安装 Playwright、Rust/Tauri/Electron 或其他浏览器；smoke 使用已有 Chrome + Node 内置 WebSocket/原生 CDP。测试使用 Node 内置 `node:test`，不引入 Vitest/Jest。
- 安装：`cd five/web && npm ci`（需联网/已批准 npm 源；cwd 必须为 `five/web`）。

## 运行

```powershell
cd D:\Develop\github\Monte-Carlo\five\web
npm ci
npm run build
npm run local
```

`npm run local` 会先执行 `prelocal`（构建 `dist/`），然后启动本地网关并**打开系统默认浏览器**（`http://127.0.0.1:<随机端口>/#five-token=<一次性片段 token>`；页面加载后立即从地址栏移除 fragment）。终端只显示 `http://127.0.0.1:<port>/` 等启动信息，**不打印 token**。Ctrl+C 停止并回收 sidecar。

常用选项/环境变量（仅启动器/测试使用，浏览器端不可配置）：

| 选项 | 环境变量 | 默认 | 说明 |
|---|---|---|---|
| `--port <n>` | `FIVE_WEB_PORT` | `0`（系统分配临时端口） | 仅绑定 `127.0.0.1` |
| `--server <path>` | `FIVE_SERVER_BIN` | `../out/p2/bin/five_server.exe` | 固定传给网关的 sidecar 可执行文件 |
| `--dist <dir>` | `FIVE_WEB_DIST` | `./dist` | 静态构建产物目录 |
| `--no-open` | `FIVE_WEB_NO_OPEN=1` | 自动打开浏览器 | 自动化/调试用；**不打印 token**（无 token 无法在普通浏览器完成握手，自动化请用 `npm run smoke` 或导入 `startGateway` 的测试） |

也可以 `npm run local -- --port 8123`。`npm run dev` 只启动 Vite 静态开发服务器（无网关/引擎，连接页会显示连接失败提示）；完整链路请用 `npm run build && npm run local` 或 `npm run smoke`。

### 脚本

| 脚本 | 作用 |
|---|---|
| `npm run typecheck` | `tsc --noEmit`（TS strict） |
| `npm run build` | typecheck + `vite build` → `dist/`（index.html、JS/CSS、theme-boot.js） |
| `npm run sync:protocol` / `check:protocol` | 从 `five/protocol/schema/v1/protocol.schema.json` 生成 TS 类型/内嵌运行时 schema，或只校验不写入 |
| `npm run sync:themes` / `check:themes` | 从 `five/docs/design/themes` 复制三套 Theme JSON/schema 到 `src/theme/themes/`，生成 `themes.generated.ts`、`theme-css.generated.ts`、`public/theme-boot.js`；`check` 只校验（若未跟踪的 `docs/design` 源不存在，`check:themes` 会以已提交副本做内部一致性校验，便于干净克隆/CI；`sync` 仍需设计源） |
| `npm test` | Node 内置测试 **31 项**：协议/fixtures（5）+ 主题/持久化/角色/glyph（9）+ 渲染模型/回放（4）+ 设置构造（5）+ 文案/错误/统计（4）+ 网关安全/生命周期（4） |
| `npm run test:gateway` | 网关 HTTP/WS 安全、Origin/token/cookie、真实 `five_server` hello/new_game、崩溃/回收 |
| `npm run smoke` | `presmoke` 构建后，用已有 Chrome headless + CDP 跑真实网关/真实 `five_server` E2E（对局/AI/取消/悔棋/提示/复盘/设置/三皮肤/错误/断线重连/紧凑视口，输出三皮肤关键状态截图；`--out-dir`、`--chrome`、`--width`、`--height` 可选） |

## 可玩功能（P3a M3–M4）

### 1. 棋盘与落子
- **落子**：点击棋盘交点，或用键盘方向键移动落点后按 `Enter` / `Space`。225 个真实 `<button class="board-point">` 覆盖在 Canvas 上作为可访问镜像与命中层；`aria-label` 包含坐标、空/黑/白、是否可落子、末手与禁手原因；使用 roving tabindex（棋盘只占一个 Tab 停靠点，方向键移动、Home/End 跳行）。命中/合法集来自 `state.legal_moves` 与 `state.forbidden_points`，不在 UI 判规则。
- **Canvas 渲染**：参数化棋盘路数/边距；5 个星位（15×15）、坐标、木/桦/石板渐变与程序化纹理、A/B 白子 `stroke`+阴影、C 黑子 360° `rim` + 下/侧 `edgeLight` 渐变弧、末手点+环、候选环+序号（AI 思考事件到达时最多 3 个）、提示环+光晕、胜线/胜点 HALO（`tokens.color.surface.raised`）+ 五子环 + 端点、禁手 ×/禁手结果 ×、复盘手数。棋子/落子规则仍只来自协议；胜线只画 `result.winning_cells`。
- **动效**：最后一手落子有约 120–360ms 淡入/缩放（取自主题 `motion.durationMs.base`）；`prefers-reduced-motion: reduce` 时禁用。主题切换不重播落子动画、不丢对局。
- **三套皮肤**：A 墨韵 Kaya（默认）、B 澄明 Studio、C 玄夜 Instrument，版本以 `src/theme/themes/manifest.json` 为准（当前均 1.1.0）。纸张/点阵/蓝图背景纹理由 `data-pattern` + token 变量驱动，首帧前由 `theme-boot.js` 应用；字体 role（serif→display）映射补齐；品牌标记为唯一随皮肤变化的文案。

### 2. 对局主链路
- 启动：`hello`（能力/规则/引擎/模型/难度/limits/默认对局）→ 自动 `new_game(hello.default_game)` → 显示真实 `state`。AI 先手（我执白）在初始 `ai_turn` 自动发一次 `request_ai`；AI 在人类落子后（`ai_turn`）自动发一次 `request_ai`，不自动重试/不自动重发 AI。
- **AI 思考**：思考卡显示从请求起的本地等待时间（服务端 `thinking` 后改用真实 `elapsed_ms`），并展示 `thinking` 事件中的模拟/深度（上限语义）/NPS/线程/候选（真实字段才显示）；「取消思考」→ `cancel(request_id)` 后暂停在 `ai_turn`，不落子；暂停卡可「让 AI 继续走」或「悔棋」；`outcome=completed`（模拟/时间/深度上限、终局）正常落子并进入下一阶段；`outcome=error` 暂停、展示本地化错误与详情，「重试思考」由用户显式触发，并在缺 state 时 `get_state` 对账。
- **悔棋（G3 默认语义）**：省略 `plies`，撤销人类最近一手及其后所有着法（AI 已应手通常 2 手；AI 未应手 1 手）。`ai_thinking` 中直接悔棋由服务端先 `superseded` 再返回完整 state，UI 清空候选并回到人类回合；无人类着法时按钮禁用并提示「还没有你的落子可以悔棋」；`no_human_move`/`ply_count` 等服务端错误按本地化文案提示；终局可悔棋（显示「悔棋并继续对局」）。`UndoData.state` 由客户端按版本去重采用。
- **提示**：仅在 `hello.capabilities` 含 `hint` 且人类回合时可用；`request_hint` 不落子、不改 `state_version`、不产生 state；可取消提示、忽略提示或「按此落子」（走正常 `make_move`）。结果展示 `best`、真实搜索统计与候选；人类落子/悔棋/新局会清除提示。当前 `analyze` 不支持，界面不展示分析入口，复盘处明确说明「实时分析未启用（analyze 不支持）」。
- **复盘基础（只读）**：仅当 `hello.capabilities` 含 `record` 时显示入口；`get_record` 当前会话，回放步骤 0..N、上一步/下一步/首尾、点击棋谱跳转（也支持 ←/→/Home/End）；AI 着法可展开录制的 `visits` 候选、`root_value`（Q 值）、`simulations`、`elapsed_ms` 与 `search_stats`；人类着法没有引擎记录；不做实时分析/重新评估。开始新局前会尽力缓存上一局记录（仅内存），空的新局打开复盘时默认显示「上一局」，可切换「本局/上一局」。不发送落子/悔棋/搜索命令。
- **设置**：顶栏「设置」→ 通用与外观（皮肤单选，即时生效、持久化）+ 对局设置（规则来自 `hello.rules`，配置字段由 `config_schema` 渲染——当前为 `overline_win`；我执黑/白/双人；AI 难度来自 `hello.difficulties`；高级搜索参数 `time_limit_ms/max_simulations/max_depth/threads/max_candidates` 可选覆盖，范围读 `hello.limits`，留空用难度默认）。所有对局设置在下一次 `new_game` 生效；当前对局有落子时先确认；非法/超限值在提交前提示并标红字段，服务端返回的 `invalid_config`/`out_of_range` 也会显示；不静默截断。模型/引擎信息来自 `hello`。
- **错误与断线**：已知协议错误码映射为中文并保留可复制的错误码；`version_conflict`/`game_over` 触发 `get_state` 对账；连接断开（sidecar 退出/WS 关闭）时保留已绘制棋盘并覆盖「连接已断开」锁定层，说明旧局不可恢复；「重新连接」= 带 HttpOnly session cookie 重新加载，网关会启动新 sidecar/新会话并回到默认新局；服务/授权不可用时错误卡提示通过本地启动器打开，不进入棋盘。不读取/打印 token。

### 3. 键盘与可访问性基础
- `Tab` 顺序：顶栏设置/复盘 → 棋盘（一个落点）→ 侧栏操作/设置入口；焦点环 2px + halo 双环。棋盘落点用方向键移动、`Enter`/`Space` 落子；`Home`/`End` 到行首/行尾。
- 全局快捷键（无模态框且焦点不在输入控件时）：`U` 悔棋（可用时）、`H` 提示（可用时）、`Esc` 取消 AI 思考或提示。模态框使用原生 `<dialog>`（Esc 关闭），确认框/设置/复盘均可用键盘操作。
- `aria-live`：状态卡 `polite`；落子/错误/断线另有 `role=status`/`role=alert` 区域；`aria-busy` 不滥用；复盘步数 `aria-live=polite`。
- 语义冗余：末手=点+环；候选=环+序号；提示=环+光晕；胜=胜线+五子环+两端点+结果文案；禁手=×+原因文案（文本镜像/侧栏 forbidden 行）；不只依赖颜色。三套皮肤按钮 hover/active/focus 对比度 ≥4.5:1（E2E 实测 A=5.74、B=4.87、C=9.08）。

## 本地网关

`gateway/local-gateway.mjs` 是一个本机薄启动器，**不解析业务 payload、不实现规则/搜索**：

```text
浏览器（同一 origin: http://127.0.0.1:<port>）
  ├─ GET /、/assets/*、/theme-boot.js   → 静态 dist 文件
  └─ WS /ws（Origin 精确校验；token 子协议或 HttpOnly session cookie）
                         │
                LocalGateway (Node, 127.0.0.1:<port>)
                  ├─ 仅 127.0.0.1 监听；Host 头精确校验；无 CORS 头
                  ├─ CSP: default-src 'none'; script-src 'self'; style-src 'self';
                  │      img-src 'self' data:; font-src 'self';
                  │      connect-src 'self' ws://127.0.0.1:<port>; base-uri 'none'; ...
                  ├─ token 每次启动 crypto.randomBytes(32).base64url 生成，常量时间比较
                  ├─ 一个已认证 WS → spawn 一个 five_server.exe --transport stdio
                  └─ stdout/stderr/stdin NDJSON 行转发；关闭/退出/崩溃清理并回收子进程
```

安全/生命周期要点：

- **仅明文 HTTP/WS 回环** `127.0.0.1`；不暴露 `0.0.0.0`/公网；无 TLS（回环内）；无 CORS 允许头；错误/拒绝响应不包含 token 或细节。
- **Token 流程**：启动器生成一次性 fragment token（`#five-token=...`）；页面由 `src/transport/websocket.ts` 在传输层读取并以 WebSocket 子协议 `five-token.<token>` 握手；`src/transport/token.ts` 在读取后立即 `history.replaceState` 去掉 fragment。token 不写日志、不写 localStorage/sessionStorage、不进 DOM/错误信息/截图；CLI 也不打印带 token 的 URL。
- **刷新重连**：握手校验 token 成功后，网关下发 `five_gateway_session=<随机不透明值>; HttpOnly; SameSite=Strict; Path=/`（**cookie 值不是 token**，服务端内存映射；每次启动清空）。页面刷新后 fragment 已不在 URL，浏览器自动携带该 HttpOnly cookie，网关可放行新的 WS 并启动**新的** sidecar/新会话。没有 token 也没有有效 cookie 的握手一律 403。这使主题 `localStorage["five.theme_id"]` 能在刷新后保留并重新连上，同时 token 不落浏览器存储。
- **Origin/Host/路径**：静态请求校验 `Host == 127.0.0.1:<port>`；WS 还要求 `Origin` 精确等于 `http://127.0.0.1:<port>`、路径严格 `/ws`、无 query；`Sec-WebSocket-Protocol` 必须包含 `five-v1`。
- **一个 WS 对应一个 sidecar**：已有活动 WS 时新握手返回 409；WS 关闭 → 结束 stdin → 等待最多 6s 让 `five_server` 按 stdio EOF 语义排空退出 → 超时强制结束。子进程崩溃/异常退出 → 关闭 WS、记录退出码/stderr 尾部（不含 token）、从活动集合移除；网关 SIGINT/SIGTERM/SIGHUP → 关闭全部 WS、结束全部子进程并等待回收。测试断言 `activeChildren=0`、`waitForIdle()` 成功。
- **静态路径防护**：拒绝 `..` 段、编码穿越、反斜杠、NUL；`realpath` 二次校验必须位于 `dist` 根内；只允许 GET/HEAD（其余 405），无目录列表；HTML `Cache-Control: no-store`，`assets/*` 长缓存，其他 `no-cache`。
- **帧约束**：单条 WS 文本消息/NDJSON 行上限 4 MiB；拒绝二进制/空消息/含 CR/LF 的文本（防行注入）；WS 缓冲与子进程 stdin 缓冲有上限；超限关闭连接；子进程 stderr 环形缓冲 64 KiB。
- 用户通过 `npm run local` 从本地启动器打开页面；**不要**直接把 P2 的 `--transport ws` 开放给浏览器（它仍无鉴权/不校验 Origin，仅作开发工具，本网关不使用它）。
- 关联服务端改动：`feat/p3-web` 上已有 `d1a2cea fix(server): add opt-in stdio EOF grace period`（C++ 侧的 `--eof-grace-ms` 可选参数，网关默认仍用 stdio EOF 排空 + 6s 兜底；本前端未改 C++）。

## 协议层（canonical schema 1.0.1）

- 真源：`five/protocol/schema/v1/protocol.schema.json`（74,437 B，sha256 `805bc128b01c96f62f368f4dac92c69e4cd895eeb7b363ef289b60c343fca634`，revision **1.0.1**，76 `$defs`，顶层 `anyOf` 31 变体）。
- `tools/sync-protocol.mjs` 从真源生成：
  - `src/protocol/generated/protocol-v1.ts`：74 interface + 3 type alias + `ProtocolMessage`；
  - `src/protocol/generated/protocol-schema.generated.ts`：内嵌运行时 schema + revision/sha 常量；
  - `src/protocol/generated/protocol-manifest.generated.ts`：来源/sha/defs/变体清单。
- `src/protocol/validate-schema.ts`：从 P2 消费端移植的零依赖 JSON Schema 子集校验器（浏览器与 Node 共用）。
- `src/protocol/client.ts`：
  - `ProtocolClient`：`hello`、`v`, `kind`, `id`, `name`, `payload`, `session` 信封；id↔resp 关联、超时、入站/出站 schema 校验（可关）、未知事件忽略并诊断、`ProtocolError` 映射；
  - `GameClient`：`session`/`state_version` 过滤、同版本 state 去重、按 `request_id` 过滤 thinking/search_finished、`waitForState`、`waitForSearchFinished`、`requestAi` 等待 `state_version` 前进、`undo` 响应 state 去重采用、`newGame` 旧 session 清理、命令封装；不会本地落子/判胜/判合法/复制规则。
  - 客户端能力基线：`thinking_candidates, search_stats, legal_moves, winning_cells, undo, hint, record, set_options_search`（`analysis` 未启用，不声明）。
- `src/app.ts` 只通过 `GameClient` 发送 `hello`、`new_game`、`make_move`、`request_ai`、`request_hint`、`cancel`、`undo`、`get_state`、`get_record`；不发送 `set_options`/`analyze`（P3a 设置面板全部走下一次 `new_game`，符合"对局设置在新局生效"的既定交互）。

## 主题（UX Theme/Token Contract v1）

- 三套主题 JSON、Schema 从 `five/docs/design/themes/` **复制**到 `src/theme/themes/`（`sync:themes`，保留来源路径/sha256/版本；`docs/design` 不被修改、不被 `git add`）。当前复制版本以 `src/theme/themes/manifest.json` 为准：**a-ink / b-studio / c-instrument 均为 1.1.0**（含可选 `components.brandMark.glyph`），contract `five.theme/v1`；系统字体、无外部纹理；默认 `a-ink`。
- `ThemeRegistry` 用 Theme v1 schema 在运行时校验三套主题；未知/无效 → 回退 `a-ink`；缺少默认主题直接抛错（构建/测试可发现）。
- 运行时：
  - `public/theme-boot.js`（阻塞式外部脚本，CSP `script-src 'self'` 允许）在首帧前读取 `localStorage["five.theme_id"]`，设置 `data-theme`/`data-scheme`/`data-pattern`/`color-scheme` 并批量注入 `--five-*` CSS 变量，避免闪皮肤；无外部依赖、无 token 处理。
  - `ThemeController`：切换时替换 CSS 变量表、更新 `data-theme`/`data-scheme`/`data-pattern`/`color-scheme`，通过 `CanvasTheme` 适配器生成主题对象并触发主棋盘与复盘 Canvas 重绘；不刷新页面、不发协议、不改变对局/会话/`state_version`、不中断搜索；浏览器标题固定为 `five · 五子棋`，不随皮肤变化；`localStorage["five.theme_id"]` 写入失败仅本次会话生效；未知 id 被忽略。**皮肤入口在「设置 → 通用与外观 → 皮肤」**（A/B/C 单选，角色 radio，`aria-checked`），对局中/搜索中均可打开设置切换。
  - 品牌标记是唯一允许随皮肤变化的文案：读取 `tokens.components.brandMark.glyph`（A=`五`、B/C=`5`），缺失、空或不符合 1–4 个非空白字符时回退 `五`（`src/theme/brand-mark.ts`）。字体 role（`serif`→display、`display`/`ui`/`mono`）由 `src/theme/font-role.ts` 映射到 `font.families` 并应用到品牌标记/标题；不会启动网络字体请求。
  - `theme-css.generated.ts` / `theme-boot.js`：由同一份主题 JSON 生成的 `--five-*` 变量表（命名遵循契约 §4.12）；当前三套分别为 277/277/278 个变量。`CanvasThemeV1` 额外携带 `surfaceRaised`（胜线/胜环 HALO）与 `motion`。
  - `src/styles/app.css` 不写死颜色值，只消费 `--five-*`；背景纹理为 token 驱动的 CSS 渐变/重复图案，无外部资源。
- Canvas 2D：`computeGeometry(canvasSize, state.geometry.size, theme.board.margin)` 参数化棋盘路数/边距/15 路 5 个星位/坐标；`BoardRenderer` 只读 `CanvasTheme`；`render/board-model.ts` 负责把 `state`（或 `GameRecord` 回放）转成显示模型。命中/可落点由 `app.ts` 的 `legal_moves` 镜像决定，渲染器不判规则。

## 测试与 QA 入口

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

已验证（本机实际运行；详细结果、截图与提交号见 `_team/reports/five-p3-web/p3a-m3m4-report.md`）：

- `check:protocol` → `PROTOCOL_CHECK PASS revision=1.0.1 sha256=805bc128…fca634 defs=76 interfaces=74 typeAliases=3 envelopeVariants=31`
- `check:themes` → `THEME_CHECK PASS themes=a-ink,b-studio,c-instrument default=a-ink`
- `typecheck` exit 0；`npm run build` exit 0
- `npm test` → **31 tests, 31 pass, 0 fail**（协议 5 / 主题 9 / 渲染模型 4 / 设置 5 / 文案 4 / 网关 4）
- `npm run smoke` → `SMOKE PASS`（真实网关 + 真实 `five_server --transport stdio` + 本机 Chrome headless/CDP，零 Playwright）：
  - 初始 A、三皮肤（设置内切换）与持久化、刷新 cookie 重连、固定标题与品牌 glyph、主题切换不改变 session/state_version 且不发送协议帧（idle 时 0/0）；
  - 设置校验（越界 `time_limit_ms` 不启动新局并显示错误）、规则字段/难度/limits/模型来自 hello；
  - 键盘落点（方向键 + Enter）与真实鼠标落点；AI 自动请求、思考中切换皮肤不中断搜索、取消不落子、暂停后恢复、AI 应手；
  - 正常悔棋（回到 0 手）、思考中悔棋（`superseded` 后回到人类回合且无迟到 AI 落子）、终局悔棋；
  - 提示取消、提示结果/搜索字段、按提示落子、取消/悔棋；复盘回放/前进后退、AI 录制 `visits` 与 `search_stats`、人类无 trace、上一局缓存与本局切换、实时分析未启用说明；
  - 双人对弈九手五连终局、胜线/结果文案、三皮肤终局态与 1100×760 紧凑视口（无横向溢出/卡片重叠）；
  - AI 先手（我执白）自动落子；真实杀掉 sidecar → 断线锁定提示/旧局不可恢复 → 重新连接（cookie 重载、新局）；无 token/无 cookie 的三皮肤错误态、顶栏「未连接」、标题固定、品牌 glyph、重新连接按钮 hover/active/focus 对比度 ≥4.5:1（C=9.08、B=4.87、A=5.74）；
  - 正常流程 console/runtime errors 0、token 不出现在 URL/UI/storage/日志；截图写入 `_team/reports/five-p3-web/screenshots/p3a-*.png`。
- 未运行 Playwright；未装 Playwright 浏览器；未修改规则/协议/旧 UI（仅将 `d1a2cea` 的 C++ 可选 `--eof-grace-ms` 留在分支历史中，本前端未改 C++）；未改 `docs/design` 原文件；未提交 `docs/design` 或 `docs/architecture`。

### QA 独立手动核对建议

1. `npm ci && npm run build && npm run local`：默认浏览器打开；页面标题固定 `five · 五子棋`；顶栏显示 `five 0.2.0`（来自 hello）与「复盘/设置」；状态卡"轮到你落子"，棋盘 15×15（由 `state.geometry` 决定），无假数据；地址栏加载后为 `http://127.0.0.1:<port>/`（无 `#five-token=…`）。
2. 在「设置 → 通用与外观」切换 A→B→C：立即可见、不刷新、不改对局/手数/会话；关闭设置后继续对局；刷新页面仍保留皮肤并用 cookie 重连新局（旧局不保留）。设置→对局设置可改难度/时间/规则字段并「开始新对局」（有落子时先确认）。
3. 实际下一局：点棋盘或方向键+Enter 落子 → AI 思考 → 取消/继续；`U`/按钮悔棋；`H`/按钮提示；终局后「复盘」逐手回放并查看 AI 统计；断线（关掉 sidecar/网关）后应显示「连接已断开」锁定层，「重新连接」回到新局。
4. Ctrl+C 停止启动器；`Get-Process five_server`/任务管理器确认无遗留 `five_server.exe`；重启后端口/token 更换（`--port 0` 每次随机）。
5. 安全与网关检查可复用 `npm run test:gateway`；完整 headless E2E：`npm run smoke`（需系统 Chrome；输出 `SMOKE PASS`）。

## 已知限制 / 下一步

- **M3–M4 范围**：已实现 P3a 2D 主链路与三套皮肤；实时分析（`analyze`）、Swap2/禁手规则插件（当前服务端仅 freestyle）、Tauri/Electron 壳、3D、可访问性完整包（读屏实测、Windows 125%/150%/200% 缩放）不在本轮。`analyze` 不支持时界面不显示分析入口，并在复盘处说明。
- **设置不调用 `set_options`**：所有对局设置（规则/难度/高级搜索参数）在下一次 `new_game` 生效；轮次中不可改规则的 `requires_new_game` 语义通过"新对局"交互体现。跨游戏设置不写回服务端；`set_options` 客户端方法仍在协议层可用（P3a UI 未调用）。
- **上一局缓存仅内存**：`previousRecord` 在开始新局前尽力 `get_record` 缓存，刷新/重新连接/关闭页面后丢失；不写 localStorage。复盘不做实时分析、不导出文件。
- **浏览器/显示范围**：仅本机 Chrome 159 headless/CDP（DPR=1，1440×900 + 1100×760）验证；Edge/WebView2/Firefox、DPR/系统缩放 125%–200%、读屏（NVDA）、高对比强制色未验证。
- **`npm run local` 自动打开浏览器**：CLI `cmd start` 路径未在无人值守 E2E 中实际弹出验证（进程内网关 + headless Chrome 已验证页面/网关/真实 sidecar）；若默认浏览器未弹出，请看终端并用系统浏览器打开启动器 URL（需重新启动 `npm run local`；token 不打印/不持久化，不能手动拼 URL）。`--no-open` 不打印 token，自动化请用 `npm run smoke` 或 `startGateway`。
- **本地网关**：仅回环 HTTP/WS（无 TLS），不能暴露到共享网络/公网；单活动 WS；不支持多窗口共享；无安装包/托盘（Tauri/Electron 在 P3b，另批）。Cookie 刷新重连的语义与 QA 已有安全复核记录一致；断开后旧对局不恢复。
- **品牌 glyph 首帧**：`theme-boot.js` 只预置 CSS 变量/属性，持久化 B/C 在模块执行前可能极短显示静态「五」；主题色/纹理首帧已应用。UX 已记录为非阻塞，可在 M3 后优化 boot 预置 glyph 或改由 CSS 渲染。
- **主题源**：三套 1.1.0 以 `src/theme/themes/manifest.json` 为准；若 UX 后续更新 `docs/design/themes/`，需 `npm run sync:themes` 并复跑 `check:themes`/测试/smoke。`docs/design` 未被 git add。
- **服务端相关**：分支历史含 C++ 的 `d1a2cea`（可选 `--eof-grace-ms`），当前网关仍用 stdio EOF 排空 + 6s 强制回收；是否采用快速回收参数由 P3/P4 合并协调，不阻塞本前端验收。`data/e2e` 中刻意制造的无 token 错误态会各产生一条浏览器 403 日志（共 3 条）；正常流程 console/runtime errors 为 0。
