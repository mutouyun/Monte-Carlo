# P3a Web 前端 · M0–M2 底座说明

> 分支：`feat/p3-web`（从 P2 交付头 `09e1e1a` 切出；本地提交，不 push、不合并）。
> 范围：**M0–M2**（工程/本地网关/协议层/主题加载/浏览器 `hello → 自动 new_game → 页面壳 + 棋盘壳`）。
> 使用手册与完整 QA 步骤见 [`five/web/README.md`](../../web/README.md)；阶段交付与证据见 `_team/reports/five-p3-web/README.md`。

## 1. 结构

```text
five/web/
├─ gateway/local-gateway.mjs   # 127.0.0.1 静态服务 + 同源 /ws + Origin/token/cookie + stdio sidecar
├─ src/
│  ├─ protocol/                # canonical schema 1.0.1 生成的类型/内嵌 schema + 零依赖校验器 + ProtocolClient/GameClient
│  ├─ transport/               # 浏览器同源 WS、token 片段引导、内存传输（测试）
│  ├─ theme/                   # ThemeRegistry、持久化、CSS 变量生成表、CanvasTheme 适配器
│  ├─ render/                  # 参数化几何 + Canvas 2D 棋盘壳（只读 CanvasTheme）
│  ├─ styles/app.css           # 全部颜色/字体/尺寸引用 --five-* 变量
│  └─ main.ts                  # hello → new_game → 渲染真实 state；皮肤切换
├─ tools/                      # sync-protocol / sync-themes / smoke-browser
├─ public/theme-boot.js        # 首帧前应用已保存主题
└─ tests/                      # node:test（协议/fixtures、主题、网关安全/生命周期/真实 five_server）
```

## 2. 关键决策（与 P3 方案 v0.2 / 群目标一致）

- **本地形态**：P3a 不安装 Rust/Tauri/Electron。Node 网关只绑定 `127.0.0.1`，提供 `dist` 静态文件与同源 `/ws`；浏览器不直连 P2 `five_server --transport ws`（该通道仍无鉴权/不校验 Origin，仅开发用）。网关把每条 WS 文本消息逐行转发到单个 `five_server.exe --transport stdio` 的 stdin，把 stdout 行转发回 WS；不解析业务 payload、不实现规则。
- **安全**：Host 头精确匹配 `127.0.0.1:<port>`；WS 要求 `Origin == http://127.0.0.1:<port>`、路径严格 `/ws`；每次启动 `crypto.randomBytes(32).base64url` 生成 token，常量时间比较；浏览器从初始 fragment 读取 token 后立即清除地址栏 fragment；token 不打印、不入日志/存储/UI。首次握手成功下发不透明的 **HttpOnly session cookie**（值不是 token），用于页面刷新后重连；无 token/无效 cookie 的握手 403。CSP 为 `default-src 'none'; script-src 'self'; style-src 'self'; img-src 'self' data:; font-src 'self'; connect-src 'self' ws://127.0.0.1:<port>; ...`，无任何 CORS 允许头；静态路径拒绝穿越并 realpath 复核；每帧/行 ≤4 MiB，拒绝二进制/CR/LF 注入。
- **一个 WS 对应一个 sidecar**：已有活动 WS 时新握手 409；WS 关闭 → stdin EOF → 最多等 6s 排空 → 强制结束；sidecar 崩溃/退出 → 关闭 WS 并记录退出码；网关退出/信号 → 关闭全部连接与子进程；不留下孤儿 `five_server`。
- **协议**：`five/protocol/schema/v1/protocol.schema.json`（revision 1.0.1，sha256 `805bc128…fca634`）是唯一真源；`sync-protocol` 生成 TS 类型与内嵌运行时 schema（74 interface + 3 type alias + 31 顶层 anyOf 变体）；`GameClient` 按 session/state_version/request_id 过滤，`state` 为唯一权威；不复制规则/不乐观落子/不做 AI 推导。M0–M2 仅发 `hello`、`new_game`（`hello.default_game`），之后只消费 state/事件；落子/AI/undo/hint 交互留给 M3/M4。
- **主题**：从 `five/docs/design/themes/` 复制三套 Theme v1 JSON（当前三套均为 1.1.0，以 `src/theme/themes/manifest.json` 记录版本与 sha256；含可选 `components.brandMark.glyph`）；ThemeRegistry 运行时用 Theme Schema 校验，默认/未知回退 `a-ink`；`localStorage["five.theme_id"]` 持久化，`public/theme-boot.js` 在首帧前应用；`--five-*` CSS 变量表与 CanvasTheme 来自同一份 token；切换即时生效，不刷新、不发协议、不改 `state_version`。`docs/design` 原文件不改、不 `git add`。
- **M0–M2 返修（F1–F4）**：错误态重新加载按钮 hover/active/focus 使用不透明 `surface.raised` + `accent.primary`（三套 ≥4.5:1）；浏览器标题固定 `five · 五子棋` 不随皮肤变化；错误/断线时顶栏 `server-info` 同步为“未连接”；品牌标记读取主题 `components.brandMark.glyph`（A=`五`、B/C=`5`，缺失/非法回退 `五`）。仅品牌标记允许随皮肤变化，DOM 结构/交互/协议/状态保持不变。
- **无硬编码颜色**：`src/styles/app.css` 全部使用 `--five-*`；Canvas 渲染器只读 `CanvasTheme`。三套主题均有 `tokens.board` Canvas 参数（A 木纹、B 桦木、C 石板；C 黑子 `edgeLight` 已接入绘制）。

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

- `npm test`：17 项 Node 测试（canonical fixtures 48/25/48 校验、协议客户端过滤/搜索/undo/错误、主题 schema/持久化/CSS 变量/Canvas/首帧脚本/固定标题/brand glyph 回退、网关静态安全/WS 鉴权/真实 `five_server` hello+new_game/帧拒绝/sidecar 崩溃回收/每次启动 token 不同）。
- `npm run smoke`：构建后用本机 Chrome headless（CDP，零 Playwright）启动真实网关+真实 `five_server`，验证 `hello → new_game → ready`、A/B/C 即时切换、`five.theme_id` 持久化、Canvas 切换重绘、HttpOnly cookie 重载重连、无 console 错误、无 token 泄漏；截图在 `_team/reports/five-p3-web/screenshots/`。
- 独立手动步骤见 `five/web/README.md` 的"测试与 QA 入口"；`npm run local` 自动打开浏览器（如需固定端口：`npm run local -- --port 8123`；sidecar 路径：`FIVE_SERVER_BIN` 或 `--server`）。`--no-open` 不打印 token，仅供自动化/调试。

## 4. 当前边界（M0–M2 不做）

- 无落子/键盘落子、无 AI 自动应手、无取消/超时/错误重试 UI、无悔棋/提示/复盘；这些属 M3/M4。
- 无完整候选/提示/胜线/禁手/落子动画/键盘光标/225 点可访问 DOM 镜像/完整三皮肤状态验收；M3 继续。
- 浏览器验证以 Chrome 为主；WebView2/Edge 未测；Tauri/Electron 属 P3b 另批；3D 后置。
- 主题/协议源更新后需分别运行 `npm run sync:themes` / `npm run sync:protocol` 并复跑测试/smoke；`check:*` 会检测未同步。
