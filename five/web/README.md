# five web · P3a M0–M2 底座

> 分支：`feat/p3-web`（从 P2 交付头 `09e1e1a` 切出；本地分支，不 push/不合并）。
> 阶段范围：**M0–M2 底座**——Vite + TypeScript strict + Canvas 2D 壳、Node 本地网关与安全、协议 v1 客户端/生成类型/运行时校验、三套主题加载与切换、浏览器 `hello → 自动 new_game → 棋盘壳`。
> **尚未实现**：落子点击/键盘落子、显式 AI 驱动、取消/超时/错误重试 UI、悔棋/提示/复盘、完整候选/提示/胜线/禁手标记、完整可访问性、3D。这些在 M3/M4 继续；本阶段只显示真实 `hello`/`state` 数据，不显示假数据，不复制规则。

## 目录

```text
five/web/
├─ package.json / package-lock.json / tsconfig.json / vite.config.ts / index.html
├─ gateway/local-gateway.mjs      # 本地 HTTP + 同源 WS + stdio 行转发 + 安全/生命周期
├─ tools/
│  ├─ sync-protocol.mjs           # canonical schema 1.0.1 -> TS 类型 + 内嵌运行时 schema
│  ├─ sync-themes.mjs             # UX Theme v1 -> web 内主题副本 + 生成 CSS 变量表 + 首帧 boot
│  └─ smoke-browser.mjs           # Chrome/CDP 无头 smoke（零 Playwright 依赖）
├─ src/
│  ├─ main.ts                     # hello -> new_game -> 棋盘壳；主题切换入口
│  ├─ protocol/                   # generated/（协议类型+schema）、validate-schema.ts、client.ts
│  ├─ transport/                 # WebSocketTransport（同源 WS + 片段 token + cookie 重连）、memory、token bootstrap
│  ├─ theme/                      # contract.ts、theme-registry.ts、canvas-theme.ts、persistence、theme-controller
│  │  ├─ themes/                  # 从 five/docs/design/themes 复制的三套 JSON + schema + manifest（含 sha256）
│  │  └─ *.generated.ts           # 自动生成，勿手改
│  ├─ render/                     # geometry.ts、board-renderer.ts（Canvas 2D 棋盘壳）
│  ├─ styles/app.css              # 只使用 --five-* CSS 变量，无硬编码颜色
│  └─ ui/                         # 预留
├─ public/theme-boot.js           # 生成的阻塞式首帧前主题脚本
├─ tests/                         # node:test（协议/fixtures、主题/持久化、网关安全/生命周期、真实 five_server）
└─ dist/                          # 构建产物（gitignore）
```

## 环境与依赖（已批准安装，本地 `five/web/node_modules`）

- Node **24.13.1**、npm 11.8.0、Chrome 159（`C:\Program Files\Google\Chrome\Application\chrome.exe`）；`five_server.exe` 沿用 P2 产物（`../out/p2/bin/five_server.exe`，sha256 `741abd9f…b3f2f`，512,000 B）。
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
| `npm run build` | typecheck + `vite build` → `dist/`（index/html、JS/CSS、theme-boot.js） |
| `npm run sync:protocol` / `check:protocol` | 从 `five/protocol/schema/v1/protocol.schema.json` 生成 TS 类型/内嵌运行时 schema，或只校验不写入 |
| `npm run sync:themes` / `check:themes` | 从 `five/docs/design/themes` 复制三套 Theme JSON/schema 到 `src/theme/themes/`，生成 `themes.generated.ts`、`theme-css.generated.ts`、`public/theme-boot.js`；`check` 只校验（若未跟踪的 `docs/design` 源不存在，`check:themes` 会以已提交副本做内部一致性校验，便于干净克隆/CI；`sync` 仍需设计源） |
| `npm test` | Node 内置测试：协议/fixtures + 主题 + 网关安全/生命周期（15 项） |
| `npm run test:gateway` | 网关 HTTP/WS 安全、Origin/token/cookie、真实 `five_server` hello/new_game、崩溃/回收 |
| `npm run smoke` | `presmoke` 构建后，用已有 Chrome headless + CDP 跑通完整浏览器链路、切换 A/B/C、重载 cookie 重连、检查错误态三皮肤按钮可读性/顶栏文案/品牌标记并截图（`--out-dir` 可选） |

## 本地网关（M0–M2）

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

## 协议层（canonical schema 1.0.1）

- 真源：`five/protocol/schema/v1/protocol.schema.json`（74,437 B，sha256 `805bc128b01c96f62f368f4dac92c69e4cd895eeb7b363ef289b60c343fca634`，revision **1.0.1**，76 `$defs`，顶层 `anyOf` 31 变体）。
- `tools/sync-protocol.mjs` 从真源生成：
  - `src/protocol/generated/protocol-v1.ts`：74 interface + 3 type alias + `ProtocolMessage`（仅类型；剥离类型后无运行时代码）；
  - `src/protocol/generated/protocol-schema.generated.ts`：内嵌运行时 schema + revision/sha 常量；
  - `src/protocol/generated/protocol-manifest.generated.ts`：来源/sha/defs/变体清单。
- `src/protocol/validate-schema.ts`：从 P2 消费端移植的零依赖 JSON Schema 子集校验器（`$ref/type/const/enum/required/properties/additionalProperties/items/min*/max*/pattern/oneOf/anyOf/allOf`），浏览器与 Node 共用。
- `src/protocol/client.ts`：
  - `ProtocolClient`：`hello`、`v`, `kind`, `id`, `name`, `payload`, `session` 信封；id↔resp 关联、超时、入站/出站 schema 校验（可关）、未知事件忽略并诊断、`ProtocolError` 映射；
  - `GameClient`：`session`/`state_version` 过滤、同版本 state 去重、按 `request_id` 过滤 thinking/search_finished、`waitForState`、`waitForSearchFinished`、`requestAi` 等待 `state_version` 前进、`undo` 响应 state 去重采用、`newGame` 旧 session 清理、命令封装；不会本地落子/判胜/判合法/复制规则。
  - 客户端能力基线：`thinking_candidates, search_stats, legal_moves, winning_cells, undo, hint, record, set_options_search`（`analysis` 未启用，不声明）。
- `src/main.ts`：连接后只做 `hello → client.newGame(hello.default_game) → 以服务端 state 渲染页面壳/棋盘壳`；不发送 `make_move`/`request_ai`/undo/hint（M3/M4 接入）。未收到 state 前不显示假棋盘；连接/握手失败显示错误卡（文案不包含 token）。

## 主题（UX Theme/Token Contract v1）

- 三套主题 JSON、Schema 从 `five/docs/design/themes/` **复制**到 `src/theme/themes/`（`sync:themes`，保留来源路径/sha256/版本；`docs/design` 不被修改、不被 `git add`）。当前复制版本以 `src/theme/themes/manifest.json` 为准：**a-ink / b-studio / c-instrument 均为 1.1.0**（含 2026-12-27 F4 新增的可选 `components.brandMark.glyph`），contract `five.theme/v1`；系统字体、无外部纹理；默认 `a-ink`。
- `ThemeRegistry` 用 Theme v1 schema 在运行时校验三套主题；未知/无效 → 回退 `a-ink`；缺少默认主题直接抛错（构建/测试可发现）。
- 运行时：
  - `public/theme-boot.js`（阻塞式外部脚本，CSP `script-src 'self'` 允许）在首帧前读取 `localStorage["five.theme_id"]`，设置 `data-theme`/`data-scheme`/`color-scheme` 并批量注入 `--five-*` CSS 变量，避免闪皮肤；无外部依赖、无 token 处理。
  - `ThemeController`：切换时替换 CSS 变量表、更新 `data-theme`/`data-scheme`/`color-scheme`，通过 `CanvasThemeAdapter` 生成 `CanvasTheme` 并触发 Canvas 重绘；不刷新页面、不发协议、不改变对局/会话/`state_version`；浏览器标题固定为 `five · 五子棋`，不随皮肤变化；`localStorage["five.theme_id"]` 写入失败仅本次会话生效；未知 id 被忽略（UI 不会触发）。设置入口在侧栏"皮肤"（A/B/C 单选，角色 radio，`aria-checked`）；评审原型底部快捷切换不属于产品 UI。
  - 品牌标记是唯一允许随皮肤变化的文案：读取 `tokens.components.brandMark.glyph`（A=`五`、B/C=`5`），缺失、空或不符合 1–4 个非空白字符时回退 `五`（`src/theme/brand-mark.ts`）；其他状态/提示/标题/错误文案不随皮肤变化。
  - `theme-css.generated.ts` / `theme-boot.js`：由同一份主题 JSON 生成的 `--five-*` 变量表（命名遵循契约 §4.12：`--five-color-*`、`--five-font-*`、`--five-space-*`、`--five-radius-*`、`--five-shadow-*`、`--five-motion-*`、`--five-focus-*`、`--five-bg-*`、`--five-board-*`、`--five-comp-*`）；当前每套约 276–277 个变量。
  - `src/styles/app.css` 不写死颜色值，只消费 `--five-*`。
- Canvas 2D（M0–M2 棋盘壳）：`computeGeometry(canvasSize, state.geometry.size, theme.board.margin)` 参数化棋盘路数/边距/星位/坐标；`BoardRenderer` 只读 `CanvasTheme`（木/桦/石板渐变、程序化纹理、网格/星位/坐标、黑白子渐变、A/B `stroke`/阴影、C `edgeLight` 轮廓、末手标记）；不写死 15×5；不读取协议/规则。当前为**空棋盘/壳**级绘制（尚无候选/提示/胜线/禁手/键盘光标/落子动画；M3 补齐）。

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

已验证（本机实际运行，详见 `_team/reports/five-p3-web/README.md` 与 `results/`）：

- `check:protocol` → `PROTOCOL_CHECK PASS revision=1.0.1 sha256=805bc128…fca634 defs=76 interfaces=74 typeAliases=3 envelopeVariants=31`
- `check:themes` → `THEME_CHECK PASS themes=a-ink,b-studio,c-instrument default=a-ink`
- `typecheck` exit 0；`npm run build` exit 0（dist JS/CSS/theme-boot 生成）
- `npm test` → **17 tests, 17 pass, 0 fail**：canonical fixtures 48 valid / 25 invalid rejected / 48 golden（消费端校验器）；协议客户端过滤、显式 AI/wait state、search_finished request_id、undo 响应 state、错误映射；主题 schema/默认/回退/持久化/CSS 变量/CanvasTheme/首帧脚本/固定 `document.title`/brand glyph 回退；网关静态安全、WS Origin/Host/token/cookie、单活动连接、真实 `five_server` hello/new_game、二进制帧拒绝、sidecar 崩溃与回收。
- `npm run smoke` → `SMOKE PASS`（Chrome headless/CDP）：真实 `five_server` 经网关跑通 `hello → new_game → ready`；A/B/C 切换不改 session/state_version、Canvas 像素变化、`five.theme_id` 持久化、`document.title` 固定、brand glyph A=五/B=5/C=5；reload 依靠 HttpOnly session cookie 重连并保持 C 皮肤；无 token/无 cookie 的错误态下三套皮肤顶栏均显示“未连接”，重新加载按钮 hover/active/focus 文本对比度 ≥4.5:1（C=9.08、B=4.87、A=5.74）；正常流程 consoleErrors=0；tokenLeaks=0；截图写入 `_team/reports/five-p3-web/screenshots/m0m2-{a-ink,b-studio,c-instrument}.png`。
- 未运行 Playwright；未装 Playwright 浏览器；未修改规则/协议/旧 UI；未改 `docs/design` 原文件；未提交 `docs/design` 或 `docs/architecture`。

### QA 独立手动核对建议

1. `npm ci && npm run build && npm run local`：应自动打开浏览器；页面顶部显示 `five 0.2.0`、`M0–M2 · schema 1.0.1`；侧栏状态"轮到你落子"，棋盘 15×15（由 `state.geometry` 决定），无假数据；地址栏在加载后应为 `http://127.0.0.1:<port>/`（无 `#five-token=…`）。
2. 在侧栏"皮肤"切换 A→B→C：无需刷新、状态/会话/手数不变；刷新页面：仍是上次皮肤，重新回到"轮到你落子"（cookie 重连新会话/新 sidecar；旧局不恢复）。
3. Ctrl+C 停止启动器；`Get-Process five_server`/任务管理器确认无遗留 `five_server.exe`；重启后端口/ token 更换（`--port 0` 每次随机）。
4. 安全抽查可直接复用 `npm run test:gateway`（无需手动抓包）；
5. 若需完整 headless 自动验收：`npm run smoke`（需系统 Chrome；输出 `SMOKE PASS`）。

## 已知限制 / 下一步

- **M0–M2 仅底座**：还不能点击落子、AI 自动应手、取消/超时/错误 UI、悔棋/提示/复盘；这些与完整三皮肤状态渲染（候选/提示/胜线/禁手/落子动画/可访问性镜像）在 M3/M4 实现，本阶段不声称可完整对弈。
- `npm run local` 的自动打开浏览器路径依赖系统 `cmd start`（Windows）；无头 smoke 用进程内网关 + CDP（已验证页面/网关/真实 sidecar）；若默认浏览器未弹出，请检查终端输出并用系统浏览器重新打开启动器 URL 需要重新启动 `npm run local`（token 不打印、不持久化，不能手动拼 URL）。
- 本机 Chrome 验证通过；Edge/WebView2/其他浏览器尚未测（P3a 浏览器验收以 Chrome 为主）；C 暗盘黑子 `edgeLight` 的实机像素对比、A/B 白子描边、焦点环/缩放/读屏在 M3/P3b 进一步验证（本阶段未渲染任何棋子，token 层校验已通过）。
- 主题文件复制于 `five/web/src/theme/themes/`，当前对应 UX 源三套均为 1.1.0（以 manifest 为准）；若 UX 后续更新 `docs/design/themes/`，需运行 `npm run sync:themes` 并复跑 `check:themes`/测试/smoke。`docs/design` 未被 git add。
- 网关仅本机回环 HTTP/WS（无 TLS），不能暴露到公网/共享网络；没有多用户/远程/账号；没有安装包/托盘（Tauri/Electron 在 P3b，另批）。
