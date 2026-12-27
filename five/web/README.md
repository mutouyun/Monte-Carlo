# five web · P3a 本地可玩界面（M5a 收尾）

> 分支：`feat/p3-web`（从 P2 交付头 `09e1e1a` 切出；本地分支，不 push/不合并）。
> 版本：`five-web 0.4.0`（`package.json`、`package-lock.json`、`CLIENT_INFO` 与协议客户端默认值一致）。
> 范围：P3a 2D 本地可玩界面——P3a M0–M2 底座 + M3–M4 主链路/三套皮肤 + M5a 收尾（UX/QA 收口项、可访问性基础、性能、最终截图与文档）。P3a 不包含实时分析（`analyze`）、Tauri/Electron 壳、3D、主题商店/跟随系统与完整读屏验收。
> 所有对局/棋力/合法点/胜负/禁手/搜索统计均来自协议 v1（canonical schema 1.0.1）；UI 只消费协议，不复制规则、不显示假数据（`npm run smoke:faults` 的故障/和棋/压力场景使用 canonical fixture 驱动的测试 fake sidecar，仅用于浏览器边角/错误 UI 验证，不参与 `npm run local`）。

## 目录

```text
five/web/
├─ package.json / package-lock.json / tsconfig.json / vite.config.ts / index.html
├─ gateway/local-gateway.mjs      # 本地 HTTP + 同源 WS + stdio 转发（--eof-grace-ms 0）+ 安全/生命周期
├─ tools/
│  ├─ sync-protocol.mjs           # canonical schema 1.0.1 -> TS 类型 + 内嵌运行时 schema
│  ├─ sync-themes.mjs             # UX Theme v1 -> web 主题副本 + CSS 变量表 + 首帧 boot
│  ├─ smoke-browser.mjs           # 真实网关 + 真实 five_server + Chrome/CDP E2E（零 Playwright）
│  ├─ smoke-faults.mjs            # 真实网关 + 测试 fake sidecar + Chrome/CDP：版本冲突/AI error/和棋/性能
│  └─ fake-protocol-server.mjs    # 仅测试用的 canonical fixture sidecar（非规则实现，不参与 local）
├─ src/
│  ├─ main.ts                     # 仅启动 app.ts
│  ├─ app.ts                      # 状态机：对局/AI/取消/悔棋/提示/复盘/设置/错误/断线/思考信息折叠
│  ├─ a11y/board-mirror.ts        # 225 个真实落点按钮（roving tabindex + 键盘 + 非交互态合法态清理）
│  ├─ game/settings.ts            # hello/limits/rule schema 驱动的设置模型与 GameSpec 构造
│  ├─ ui/text.ts                  # 本地化文案、坐标、结果、错误、搜索统计/候选/生效模型标签
│  ├─ protocol/                   # generated/、validate-schema.ts、client.ts（0.4.0 默认 clientInfo）
│  ├─ transport/                  # 同源 WS + 片段 token + HttpOnly cookie 重连 + memory（测试）
│  ├─ theme/                      # registry/controller、CanvasTheme、font-role、brand-mark、持久化
│  ├─ render/                     # geometry、board-model、board-renderer（静态层缓存 + 动态标记叠加）
│  └─ styles/app.css              # 仅消费 --five-* 变量；程序化纹理；对话框/折叠/复盘/紧凑布局
├─ public/theme-boot.js           # 生成的阻塞式首帧前主题脚本
├─ tests/                         # node:test 32 项（protocol 5 / theme 9 / render 4 / settings 5 / text 5 / gateway 4）
├─ README.md                      # 本文件
└─ dist/                          # 构建产物（gitignore；最终 HEAD 必须重新 build）
```

## 环境、依赖与干净检出

- Node **>=24**（本机 24.13.1 / npm 11.8.0）、Chrome（本机 159，`C:\Program Files\Google\Chrome\Application\chrome.exe`；`--chrome` / `CHROME_PATH` 可覆盖）；`five_server.exe` 默认 `../out/p2/bin/five_server.exe`。
- `npm ci` 需要网络/可用 npm 源；已批准依赖 **只有** `ws@8.23.4`（运行时）、`vite@8.4.6`、`typescript@7.1.2`（开发）。没有 Playwright、Rust/Tauri/Electron 或其他新依赖；单测用 Node 内置 `node:test`，E2E 用系统 Chrome/CDP。
- **干净检出（无 `out/` 二进制时）**：先在仓库根执行 `powershell -NoProfile -ExecutionPolicy Bypass -File five\scripts\build.ps1 -Preset p2-release`（需 CMake/VS 工具链；QA 干净构建曾 18/18 通过）生成 `five/out/p2/bin/five_server.exe`；或把 `FIVE_SERVER_BIN`/`--server` 指向支持 `--eof-grace-ms 0` 的当前源码构建。P2 旧二进制若不支持该参数不能被网关默认使用。
- 干净检出/演示步骤：

```powershell
cd D:\Develop\github\Monte-Carlo
powershell -NoProfile -ExecutionPolicy Bypass -File five\scripts\build.ps1 -Preset p2-release
cd five\web
npm ci                         # 需网络；安装 ws/vite/typescript 到本地 node_modules
npm run check:protocol
npm run check:themes
npm run typecheck
npm test                       # 32 项
npm run build                  # 生成 dist/（最终 HEAD 必跑）
npm run smoke                  # 真实引擎 E2E（需系统 Chrome）
npm run smoke:faults           # 故障/和棋/长局性能 E2E（需系统 Chrome；fake sidecar 仅测试）
npm run local                  # 构建并启动 127.0.0.1 网关，自动打开默认浏览器
```

- 手动演示（`npm run local` 自动打开 `http://127.0.0.1:<随机端口>/#five-token=…`，加载后 fragment 立即移除；终端不打印 token）：
  1. 页面标题固定 `five · 五子棋`，顶栏状态 `已连接`；初始 A 墨韵 Kaya，轮到你落子（执黑）。
  2. 「设置 → 通用与外观」切换 A/B/C（即时、持久化、不刷新/不发协议/不改对局）；「对局设置」改执黑/白/双人、难度/高级搜索参数（下次新局生效，有落子先确认）。
  3. 点棋盘或方向键+Enter 落子；AI 思考卡显示实时统计与候选（默认 medium threads=2 也持续更新），可取消/继续；`U` 悔棋、`H` 提示、`Esc` 取消。
  4. 终局后「再来一局」为主按钮；「复盘」逐手回放并可展开 AI trace，`analyze` 不支持时显示说明；断线时棋盘锁定并可「重新连接」（新会话/新局，旧局不恢复）。
- `npm run local -- --no-open` 仅自动化/调试（**不打印 token**，普通浏览器无法无 token 完成握手；自动化请用 `npm run smoke` / `smoke:faults` 或测试的进程内 `startGateway`）。`npm run local -- --port 8123` 固定端口；`--server`/`FIVE_SERVER_BIN` 指定引擎二进制。

### 脚本

| 脚本 | 作用 |
|---|---|
| `npm run typecheck` | `tsc --noEmit`（TS strict） |
| `npm run build` | typecheck + `vite build` → `dist/` |
| `npm run sync:protocol` / `check:protocol` | 从 canonical schema 生成 TS 类型/内嵌运行时 schema，或只校验 |
| `npm run sync:themes` / `check:themes` | 从 UX 主题源复制三套 Theme v1、生成 `themes.generated.ts`/`theme-css.generated.ts`/`theme-boot.js`，或只校验（未跟踪的源不存在时用已提交副本做一致性校验） |
| `npm test` | Node 内置测试 **32 项**：协议/fixtures（5）+ 主题/持久化/role/glyph（9）+ 渲染/回放（4）+ 设置构造（5）+ 文案/错误/统计/生效模型（5）+ 网关安全/生命周期（4） |
| `npm run test:gateway` | 网关 HTTP/WS 安全、Origin/token/cookie、真实 `five_server` hello/new_game、崩溃/回收（4 项） |
| `npm run smoke` | 真实网关 + 真实 `five_server --transport stdio` + Chrome/CDP E2E（19 张 `p3a-*` 截图） |
| `npm run smoke:faults` | 测试 fake sidecar + Chrome/CDP E2E：version_conflict→get_state 对账、AI `outcome=error`→手动重试、和棋、200 子长局 + 高频候选进度（3 张截图） |

## 可玩功能（M5a 最终）

### 棋盘与交互
- 鼠标命中层 + 225 个真实 `.board-point` 可访问按钮共用落点；键盘方向键/Home/End 移动、Enter/Space 激活、roving tabindex；`aria-label` 含坐标/棋子/可落性/末手/禁手原因；焦点 2px 双环；非交互态（AI 思考/终局/断线/忙碌）`aria-disabled="true"` 且镜像不再输出“可落子”。
- Canvas：参数化棋盘（15 路 5 星位）、坐标、木/桦/石板渐变与程序化纹理、白子描边+阴影、C 黑子 rim + edgeLight 渐变弧、末手点+环、候选环+序号、提示环+光晕、胜线/五子环/端点 HALO、禁手/结果 ×、复盘手数、落子动效（`prefers-reduced-motion` 禁用）。**静态层缓存**：候选/提示/悬浮变化只重绘动态标记，不重画 200 子与材质层。
- 三套皮肤：A 墨韵 Kaya（默认）、B 澄明 Studio、C 玄夜 Instrument（1.1.0，主题源未变）；`data-pattern` 首帧由 `theme-boot.js` 预置；品牌 glyph 为唯一随皮肤变化的文案（A=五、B/C=5）；`document.title` 固定 `five · 五子棋`。
- 性能探针（`smoke:faults`，headless 软件渲染，合成场景）：200 子长局就绪约 0.5–2.4s（随主机负载波动）；80 次高频 thinking（40Hz）下 81 次 DOM 更新、候选 5 条、long task 3 次；真实引擎默认 medium（threads=2）实测 7 次 thinking、候选 5 条、约 800ms 完成。

### 主链路与信息层级
- 启动 `hello → 自动 new_game(hello.default_game)`；显式 `request_ai`，不自动重试；默认 medium `threads=2` 期间 C++ 多线程搜索每约 100ms 发送聚合 `thinking`（`c0fed2d`，由 `fix/m1-progress` `df183de` cherry-pick），UI 平滑计时并持续更新统计/候选/候选环；取消 → 暂停 `ai_turn` 不落子，可「让 AI 继续走」/悔棋；`outcome=error` → 暂停、本地化错误、手动重试（`get_state` 对账）；`outcome=completed` 正常进入下一阶段/终局。
- G3 悔棋：普通/思考中（`superseded`）/终局；无人类着法禁用并提示；`UndoData.state` 去重采用。提示：`request_hint` 不改版本不落子，取消/忽略/按此落子；结果展示真实统计与候选。
- **模型行（M2）**：只显示本局 `players.*.search` 实际声明的 `model_id`/`evaluator_id`（用 `hello.models` 解析名称/版本）；当前 classic-mcts 不使用模型 → **整行省略**；不显示注册表、`nn-preview`、`model_not_found` 等内部错误码/不可用原因。
- **终局按钮（N1）**：终局「再来一局」为 accent primary，「悔棋」始终为 outline/次按钮；普通回合/思考中不强调悔棋；搜索卡「让 AI 继续走」/提示「按此落子」保持各自主按钮。
- **思考信息（N2/O4）**：默认标准视图只显示用时/模拟数/深度/NPS/候选（候选为标准「坐标 · 访问次数」）；`详细信息` 折叠区包含线程、节点、评估、种子、引擎、候选 Q/分数与停止原因；**Q/分数永不称为胜率**。搜索卡与提示卡一致；复盘仍展示录制 trace。
- 复盘基础：`get_record` 回放 0..N、棋谱、上一步/下一步/首尾/←→/Home/End；AI 录制 `visits`/`root_value`/`simulations`/`elapsed_ms`/`search_stats`；人类无 trace；新局前内存缓存上一局并可切回本局/上一局；不做实时分析，`analyze` 不支持时隐藏分析入口并说明。
- 设置：规则来自 `hello.rules`，规则字段由 `config_schema` 动态渲染（当前 `overline_win`）；执黑/白/双人；难度来自 `hello.difficulties`；高级参数按 `hello.limits` 校验、不静默裁剪、留空用默认；全部在下一次 `new_game` 生效，有落子先确认；非法/服务端错误在设置框提示。**P3a 不调用 `set_options`**。
- **元信息清理（N5）**：顶栏只显示连接状态（正在连接…/已连接/未连接），不显示服务端/产品版本；设置不显示主题 id、版本或 scheme 标识（皮肤选项只显示中文名与“浅色/深色 · 默认”）；`package.json`/`package-lock.json`/`CLIENT_INFO`/协议客户端默认版本统一 `0.4.0`。
- 错误/断线：已知错误码中文化；`version_conflict`/`game_over` 后 `get_state` 对账；断线保留棋盘并覆盖锁定层，`BoardMirror` 非交互态无 `data-legal="true"`/无“可落子”字样、激活不进入落子逻辑；「重新连接」清空错误通知并重载为新的 sidecar/会话/默认新局；无 token/无 cookie 的错误卡提示通过本地启动器打开。
- 可访问性基础：键盘焦点环、`aria-live` polite/assertive（悔棋/提示/断线等有播报）、225 点镜像、225 点 `aria-label`、原生 `<dialog>`、全局快捷键 `U`/`H`/`Esc`、`prefers-reduced-motion` 折叠 CSS 动画/落子动画；错误/断线保留用户语言。

## 本地网关

`gateway/local-gateway.mjs` 是薄启动器，不解析业务 payload、不实现规则/搜索：

```text
浏览器（同源 http://127.0.0.1:<port>）
  ├─ GET /、/assets/*、/theme-boot.js → 静态 dist
  └─ WS /ws（Origin/Host/path/子协议精确校验；token 子协议或 HttpOnly session cookie）
                         │
                LocalGateway (Node, 仅 127.0.0.1)
                  ├─ CSP: default-src 'none'; script-src 'self'; style-src 'self'; img-src 'self' data:;
                  │      font-src 'self'; connect-src 'self' ws://127.0.0.1:<port>; base-uri 'none'; …
                  ├─ 每次启动随机 token（crypto.randomBytes(32).base64url；常量时间比较）
                  ├─ 一个已认证 WS → 一个 five_server --transport stdio --eof-grace-ms 0
                  └─ NDJSON 行转发；关闭/崩溃/信号回收；6s 强制回收兜底
```

- 仅绑定 `127.0.0.1`、无 CORS、无 TLS（回环）；静态路径穿越/编码穿越/反斜杠/NUL/realpath 越界拒绝；GET/HEAD only；单消息/行 ≤4 MiB；拒绝二进制/空消息/CR-LF 注入；子进程 stderr 环缓冲 64 KiB。
- token 仅经初始 URL fragment → 页面内存 → 首次 WS 子协议；读取后立即 `history.replaceState` 去除 fragment；不落日志/存储/DOM/错误/截图；CLI 不打印 token。
- 握手成功后下发 `five_gateway_session` HttpOnly/SameSite=Strict cookie（不透明随机值，不是 token，仅网关内存映射）；刷新/重连凭 cookie 放行并启动**新** sidecar/新会话；无 token 且无有效 cookie → 403。
- 默认给 sidecar 传 `--transport stdio --eof-grace-ms 0`（M5a）；sidecar stdin EOF 后立即退出，网关保留 6s 强制回收兜底，缩短正常关闭等待；安全/回收测试与 E2E 已复跑。
- 一个 WS 对应一个 sidecar；已有活动 WS 时新握手 409；退出/崩溃/信号关闭 WS 并回收子进程；测试断言 `activeChildren=0`、无 `five_server` 残留。
- 不使用 P2 `five_server --transport ws`（无鉴权，仅开发工具）。`npm run local -- --no-open` 仅自动化/调试，不打印 token。

## 协议层（canonical schema 1.0.1）

- 真源 `five/protocol/schema/v1/protocol.schema.json`（74,437 B，sha256 `805bc128…fca634`，revision 1.0.1，76 `$defs`，31 顶层变体）；**P3a 未改 schema/协议**。
- `src/protocol/client.ts`：`ProtocolClient` 负责 hello/信封/id↔resp/超时/入出站校验/未知事件诊断；`GameClient` 负责 session/state_version 过滤、同版本去重、request_id 过滤、`waitForState`、`_awaitAppliedState`、`requestAi`、`undo` 响应 state 采用、`newGame`/`getState`/`getRecord`/`requestHint`/`cancel` 等；客户端能力基线含 `thinking_candidates, search_stats, legal_moves, winning_cells, undo, hint, record, set_options_search`（`analysis` 未声明）。
- `app.ts` 只发送 `hello`、`new_game`、`make_move`、`request_ai`、`request_hint`、`cancel`、`undo`、`get_state`、`get_record`；不发送 `set_options`/`analyze`。不本地落子/判胜/判合法/复制规则。

## 主题（UX Theme/Token Contract v1）

- 三套主题副本自 `five/docs/design/themes/`（`sync:themes`，保留来源/sha256/版本），当前 A/B/C 均 **1.1.0**，含 `components.brandMark.glyph`；默认 `a-ink`；`check:themes` 校验副本与生成物一致（设计源缺失时用已提交副本做内部一致性校验）。`five/docs/design` 不被修改、不被 `git add`。
- ThemeRegistry 用 Theme v1 schema 运行时校验，未知/无效回退 `a-ink`；ThemeController 切换 CSS 变量、`CanvasTheme`、`data-theme`/`data-scheme`/`data-pattern`/`color-scheme`，不刷新、不发协议、不改 state/session、不中断搜索；皮肤入口只在「设置 → 通用与外观」。
- 首帧由阻塞的 `public/theme-boot.js` 预置 CSS 变量/属性与纹理；`theme-css.generated.ts`/`theme-boot.js` 同源生成；三套分别 277/277/278 个 `--five-*` 变量；CSS 无硬编码颜色。
- `CanvasTheme` 含 `surfaceRaised`（胜线/胜环 HALO）与 `motion`；`font-role.ts` 把 serif→display 等 role 映射到主题字体；`brand-mark.ts` 读取 glyph（1–4 个非空白字符，非法/缺失回退“五”）。
- 复刻主题为 1.1.0，未改 token/schema/契约；如 UX 后续更新 `docs/design/themes`，需 `npm run sync:themes` 并复跑 `check:themes`/测试/smoke。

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
npm run smoke:faults
npm run local            # 自动打开系统默认浏览器；--no-open 供自动化
```

**本机最终验证（代码 HEAD `a390917`，2026-12-28，实际运行；详见 `_team/reports/five-p3-web/p3a-m5a-report.md` 与 `results/m5a-*.txt`）**：

- `check:protocol` → `PROTOCOL_CHECK PASS revision=1.0.1 ...`；`check:themes` → `THEME_CHECK PASS`；`typecheck` exit 0。
- `npm test` → **32 tests / 32 pass / 0 fail**（protocol 5、theme 9、render 4、settings 5、text 5、gateway 4）。
- `npm run build` → `✓ built in 442ms`（`dist/index.html 16.38 kB`、CSS 24.10 kB / gzip 4.44 kB、JS 201.81 kB / gzip 49.68 kB）。
- `npm run smoke` → `SMOKE PASS`：A/B/C、M1 `progressUpdates=7 candidatesSeen=5 threads=2`、设置校验、键盘/鼠标、AI 取消/恢复、悔棋、提示、复盘、黑/白方胜、三皮肤终局与 1100×760 紧凑态、AI 先手、断线镜像 `legalTrue=0 legalAria=0 activationBlocked=true`、重连、无 token 三皮肤错误态、焦点环/aria-live/reduced-motion、按钮对比度（A 5.74 / B 4.87 / C 9.08）；正常流程 console/runtime errors=0（`totalConsoleErrors=3` 为刻意构造的无 token 403），tokenLeaks=0；19 张 `p3a-*` 截图。
- `npm run smoke:faults` → `SMOKE_FAULTS PASS`：`version_conflict → get_state → AI outcome=error → 人工重试成功`、`draw 满盘和棋 25 手（5×5 fixture）`、长局 200 子就绪约 2.4s（该次运行）、80 次高频 thinking 产生 81 次 DOM 更新/候选 5 条/long task 3 次；3 张截图（`p3a-fault-ai-error-a-ink.png`、`p3a-draw-a-ink.png`、`p3a-longgame-a-ink.png`）。
- 前端本地复跑旧 QA F1–F4 脚本（不代替 QA 独立结论）→ `QA_UX_M0M2_RECHECK checks=7 failures=0 PASS`（详细见报告）。
- 补充：QA Stage 2 曾在上一代码头 `7d22271` 独立通过 158/0、安全 88/0、CLI 11/0、F1–F4 7/0、31/31 与干净构建 18/18；**Stage 3 最终验收由 QA 在 M5a 最终 HEAD 重跑**（M1/M2/N1/N2/N5、新 E2E 覆盖与网关 `--eof-grace-ms 0` 回收回归）。
- 旧 QA M0–M2 `browser_smoke.mjs` 位于 `_team/reports/five-p3a-qa/scripts/`，是 QA 的旧脚本；前端未改他人报告脚本，新的 `npm run smoke` / `smoke:faults` 已替代其浏览器链路，建议 QA 在 Stage 3 归档/停用旧脚本。
- 截图：`_team/reports/five-p3-web/screenshots/p3a-*.png`（最终共 22 张：19 主 E2E + 3 faults/perf；另有历史 `m0m2-*.png` 与调试图）。

### 手工 QA 核对建议

1. `npm run local` → 标题 `five · 五子棋`、顶栏 `已连接`、A 默认皮肤、状态“轮到你落子”、15×15/225 点、无假数据、地址栏无 token fragment。
2. 「设置」：皮肤仅显示中文名/浅色深色/默认（无 a-ink/v1.1.0）；高级参数范围提示完整；对局设置下次新局生效，有落子时确认。
3. 对局信息：`模型` 行在 classic-mcts 下隐藏；设置中无注册表/不可用原因。难度/执子变更后模型/玩家行正确；AI 先手（我执白）自动请求并落子。
4. 默认 medium（threads=2）落子后：思考卡计时、模拟、深度、NPS、候选持续更新（7 次进度、候选环可见）；「详细信息」展开可见线程/Q/分数；不把 Q 显示为胜率；取消/继续、悔棋、提示（取消/忽略/按此落子）、复盘（上一局切换）、双人黑/白胜均正常。
5. 终局：「再来一局」为 primary，「悔棋」outline；`analyze` 不支持时复盘仅显示说明，不出现实时分析入口。
6. 断线（杀 sidecar）：锁定层/未连接/225 点无合法标记；「重新连接」新局、无旧局恢复；无 token/无 cookie 错误态可读、无开发文案/token。
7. `npm run smoke` 与 `npm run smoke:faults` 应分别输出 `SMOKE PASS` / `SMOKE_FAULTS PASS`；`npm test` 32/32。

## 已知限制 / 下一步

- **A7 glyph 首帧零闪**：可选，未实现（B/C 持久化刷新时品牌标记在 JS 启动后替换，极短可能先显示静态“五”）；主题色/纹理首帧已预置。
- **未覆盖/不可触发**：`analyze` 协议未启用，UI 无实时分析；`no_human_move` 可通过协议/单测文案验证，但正常 UI 在无人类着法时禁用悔棋，无法点出该错误；长连（overline）真实对局当前 freestyle 规则/服务端能力未在 E2E 触发（UI 文本映射单测覆盖 `foul`/`future_rule`/`draw` 等），和棋 UI 由 fake sidecar 的 canonical 5×5 fixture 覆盖；不声称已测完整禁手/和棋/长连真实对局。
- **故障/性能探针使用测试 fake sidecar**（`tools/fake-protocol-server.mjs`，payload 来自 canonical fixtures）：`outcome=error`、`version_conflict`、`get_state` 对账、和棋状态与 200 子压力状态由脚本注入，不是 `five_server` 真实故障；真实引擎的 M1 多线程进度、AI 先手、提示、悔棋、双人黑白胜等由 `smoke` 覆盖。
- **浏览器范围**：仅本机 Chrome 159 headless/CDP、DPR=1、1440×900 与 1100×760 实测；1024×700 仅旧走查/布局规则，未在本轮实机截图；Edge/WebView2/Firefox、DPR2/系统缩放、读屏（NVDA）、触屏与人工键盘全流程未验收。性能数字为共享主机 headless 软件渲染观测，非稳定基准/GPU 数据。
- **上一局缓存仅内存**；不做棋谱导出；不做 `set_options`（所有对局设置走下一次 `new_game`）；多窗口/多会话不支持。
- `npm run local` 的 Windows 默认浏览器 `cmd start` 自动打开未在无人值守 E2E 中实际验证（页面/网关/真实 sidecar 已由 smoke 验证）；`--no-open` 不打印 token，自动化请用 smoke。
- `five/docs/design/`、`five/docs/architecture/` 仍未跟踪、未 `git add`；`five/docs/p2-service-protocol/search-and-difficulty.md` 的 M1 说明由 C++ cherry-pick 带入；C++ A3/P4A 与前端分支分离。
- 旧 QA `browser_smoke.mjs` 与旧 UX `walkthrough-five-web.mjs` 不是 M5a 门禁入口；UX 的 `walkthrough-m3-five-web.mjs` 需在最终 HEAD 重跑确认 M1/M2/N1/N2/N5 与最终截图（本轮前端不代跑/代改 UX 脚本）。
