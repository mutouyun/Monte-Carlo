# five · UI/UX 设计目录（P3 设计评审包 v0.3 · 皮肤化 · 待确认）

> 状态：**用户已确认 P3a（一套框架 + 三套内置皮肤、默认 A、本地 server + 浏览器）；v0.3 为设计基线，P3a 落地修订见下**；本目录是设计文档、令牌/皮肤包、校验脚本与静态评审原型，**不是生产前端代码**。
>
> **P3a 落地更新（2026-12-27，最新）**：`five/web` M0–M2 已落地；三套主题包现为 **`1.1.0`**（A 的棋盘值为 1.0.1；B/C 另含 1.0.2 的 4 个组件文本色补丁；1.1.0 三套新增可选 `components.brandMark.glyph`：A=`五`、B/C=`5`，缺省回退`五`，仅品牌标记允许随主题变化），见 [`themes/README.md`](./themes/README.md)。契约新增 §8.1 棋盘标记绘制规范、组件文本补丁与 §4.10 品牌标记字段，见 [`theme-contract-v1.md`](./theme-contract-v1.md)。真实页面（三皮肤/持久化/回退/错误态/布局）走查、字段映射对账与前端必须修清单见 [Stage 1 走查报告](D:/Develop/github/_team/reports/five-p3-ux/stage1-theme-mapping-and-m0m2-walkthrough.md)。
> 新指示（2026-12-27）：用户希望"一套框架 + 多套皮肤"——A/B/C 三个方向不再三选一，改为**同一框架下的三套内置皮肤**（A `a-ink` 默认，B `b-studio`、C `c-instrument` 可切换）；P3a 采用用户认可的**本地 server + 浏览器 localhost**方案。
> 基线：协议 v1 canonical schema **revision 1.0.1**，sha256 `805bc128b01c96f62f368f4dac92c69e4cd895eeb7b363ef289b60c343fca634`；P2 交付头 `09e1e1a`（`feat/p2-service-protocol`）；前端消费端需求 v0.4。
> 日期：2026-12-27 · 角色：UX/视觉 · 依据：架构方案 v1.1（Q1–Q10）、`five/docs/p2-service-protocol/*`、`_team/reports/five-p2-frontend/*`、`_team/reports/five-frontend-prefeasibility/*`、`_team/RND-PROCESS.md`。

## 先看什么（v0.3 评审路径）

1. **皮肤可切换原型（建议先开）**：[`mockups/skin-shell-v0.3.html`](./mockups/skin-shell-v0.3.html) — 单文件、无外部依赖。**同一 DOM/交互/场景**下切换 A/B/C；底部评审条有皮肤快捷切换（`?clean=1` 隐藏）、设置 → 通用与外观 也有"皮肤"单选；默认 A；选择写入 `localStorage["five.theme_id"]`；URL 可用 `?theme=a-ink|b-studio|c-instrument&scene=turn|thinking|won|review|settings|fallback`。
   - 截图：[A 轮到你](./screenshots/skin-v0.3-a-ink-turn.png) · [B 轮到你](./screenshots/skin-v0.3-b-studio-turn.png) · [C 轮到你](./screenshots/skin-v0.3-c-instrument-turn.png) · [评审条切换皮肤](./screenshots/skin-v0.3-switcher.png) · [设置里的皮肤选择器](./screenshots/skin-v0.3-skin-picker.png) · 各皮肤 AI 思考场景 `skin-v0.3-{a-ink,b-studio,c-instrument}-thinking.png`。
2. **P3 设计评审包 v0.3（主文档）**：[`five-p3-design-review-v0.3.md`](./five-p3-design-review-v0.3.md) — **§0 最小待用户确认项在前**；皮肤化变更、三套皮肤一览、切换入口/持久化/回退、逐皮肤无障碍检查、P3a"本地 server + 浏览器 localhost"与 WS 安全前置、P3b/3D 延续、验证证据。
3. **主题/皮肤契约 v1**：[`theme-contract-v1.md`](./theme-contract-v1.md) — 硬约束（换肤不改布局/交互/协议/状态逻辑）、Theme/Token 字段与语义、棋盘/组件 token、CSS 变量与 Canvas 2D 单一来源映射、加载/切换/回退、无障碍与对比度契约、版本/新增皮肤流程。
4. **三套皮肤 token 包**：[`themes/a-ink.theme.v1.json`](./themes/a-ink.theme.v1.json)（默认，light）、[`themes/b-studio.theme.v1.json`](./themes/b-studio.theme.v1.json)（light）、[`themes/c-instrument.theme.v1.json`](./themes/c-instrument.theme.v1.json)（dark）；Schema [`themes/theme.v1.schema.json`](./themes/theme.v1.schema.json)；校验脚本 [`themes/validate-themes.mjs`](./themes/validate-themes.mjs)；说明 [`themes/README.md`](./themes/README.md)。
5. **P3 协议对齐与状态规范（继续有效）**：[`five-p3-design-review-v0.2.md`](./five-p3-design-review-v0.2.md)（I1–I10 覆盖、G3 悔棋、取消/超时/提示/复盘/错误/重连状态与文案、P3a/P3b、3D 评估、评审看板）与 [`mockups/p3-review-board-v0.2.html`](./mockups/p3-review-board-v0.2.html)、[`diagrams/p3-state-machine-v0.2.svg`](./diagrams/p3-state-machine-v0.2.svg)。**v0.2 中 O1/O2/O12/O15/O8 的"三选一/跟随系统/需 Rust 才能 P3a"等表述已被 v0.3 更新**；其余结论继续有效。
6. **历史（v0.1 视觉方向原型与令牌）**：[`five-ui-direction-v0.1.md`](./five-ui-direction-v0.1.md)、[`tokens.recommended.v0.1.json`](./tokens.recommended.v0.1.json)、`mockups/direction-*.html`、`screenshots/a-*|b-studio-*|c-instrument-*.png`。数据为示意；协议对齐以 v0.2/v0.3 为准；v0.3 皮肤原型保留其视觉观感。

## 最小待用户确认（详见 v0.3 §0）

- **S1 默认皮肤**：三套都内置，**默认 A 墨韵 Kaya**（`a-ink`）——是否接受？（用户已提出"用皮肤方式加载"，本版据此采纳；不再三选一）
- **S2 切换入口/持久化**：设置 → 通用与外观 → 皮肤；即时生效、不新开对局、不改对局/协议；`localStorage["five.theme_id"]`；默认 A、无效回退 A；**不做跟随系统自动切皮肤**（A/B 浅、C 深；未来可做每皮肤 light/dark 变体）。
- **S3 P3a 交付形态**：**本地 server + 浏览器 `http://127.0.0.1:<port>/`**（浏览器不能走 stdio，故用 `five_server` 的 WS；先以 Node/启动器托管静态资源）；**浏览器接入前必须补齐** WS 仅 `127.0.0.1` + `Origin` 校验 + 每次启动随机 token（P2 WS 目前无鉴权/不校验 Origin；由前端+C++ 对齐实现）；**P3a 不需要 Rust**，Tauri 打包放 P3b（另需安装批准）。
- **S4 皮肤范围**：P3 只内置三套（P3a 即支持切换/持久化/回退）；新增皮肤按契约只加 JSON/资源、不改核心（P4+ 预留）；不做用户导入/主题商店/在线下载；A 的衬线字体内置子集放 P3b 可选。
- **S5 延续 v0.2 待拍板项**：O14 复盘不做实时分析；O11 `hello` 后自动 `new_game`；O6 推荐 A（思考中允许"取消思考并悔棋"；P3a 可先 B）；O5 取消后暂停、不自动重试；O12 浏览器版无自定义标题栏（Tauri 系统原生）；O3/O4/O7/O9/O10/O13/O16 可在 P3 进行中定。

> 一句话回复即可启动："默认 A，三套都内置，按推荐来"（S3 的 WS 安全补齐建议同时批准排入 P3a 首周）。

## 推荐摘要（v0.3）

- **一套框架 + 三套内置皮肤**：同一 DOM/布局骨架/组件/交互/状态机/协议；皮肤包 `themes/*.theme.v1.json` 同时驱动 CSS 变量与 Canvas 2D（单一 token 源）。
- **默认 A 墨韵 Kaya**（暖木/宣纸/朱砂，衬线标题）；B 澄明 Studio（白工作室/钴蓝，工具感）；C 玄夜 Instrument（墨蓝暗盘/青色数据/黄铜胜利）。
- **不是纯换色**：三套都需要自己的 `tokens.board` Canvas 参数（木/石材质、棋子渐变、轮廓光、标记颜色等）；A 另有衬线字体资源候选；三套都有程序化背景纹理（纸纹/点阵/蓝图格线）且 P3a 无需外部资源。
- **无障碍**：3 皮肤 × 12 项文本/焦点对比度 = 36 项全部 PASS（`validate-themes` 0 failures）；A 辅助文字由 v0.1 的 `#7A6E5E` 修正为 `#746858`（应用底色 4.23→4.62）；A/B 白子必须保留描边+阴影（本体 1.08–1.81）；**C 暗盘黑子本体 1.07–1.27:1，必须保留青蓝轮廓光 `edgeLight`（对亮部 3.46）**；末手/候选/胜利标记必须保留环/光晕+形状+文案冗余。
- **P3a**：本地 server + 浏览器 localhost（WS 安全三件套为前置）+ 主链路（hello → 自动新局 → 落子 → AI 思考/取消/超时/错误 → 终局 → 新对局设置）+ 三套皮肤切换/持久化；P3b = 悔棋、提示、复盘录制数据、完整 a11y、音效/字体、Tauri/Electron 壳打包；3D 仍 P3 后评估（O13 不变）。

## 目录

```
five/docs/design/
├─ README.md                                   ← 本文件
├─ five-p3-design-review-v0.3.md               ← P3 设计评审包 v0.3（皮肤化 + 本地 localhost P3a）
├─ theme-contract-v1.md                        ← Theme/Token 契约 v1（皮肤包规范）
├─ five-p3-design-review-v0.2.md               ← P3 设计评审包 v0.2（协议对齐版，多数结论延续）
├─ five-ui-direction-v0.1.md                   ← v0.1 视觉与交互方向（历史；视觉参考仍有效）
├─ tokens.recommended.v0.1.json                ← v0.1 推荐方向 A 令牌草案（历史）
├─ themes/
│  ├─ README.md                                ← 皮肤包说明、校验结果、如何新增皮肤
│  ├─ theme.v1.schema.json                     ← JSON Schema（draft 2020-12，$id=urn:five:theme:v1）
│  ├─ a-ink.theme.v1.json                      ← 默认皮肤（墨韵 Kaya，light）
│  ├─ b-studio.theme.v1.json                   ← 澄明 Studio（light）
│  ├─ c-instrument.theme.v1.json               ← 玄夜 Instrument（dark）
│  └─ validate-themes.mjs                      ← 零依赖校验（字段/类型/回退/对比度/棋盘可读性建议）
├─ diagrams/
│  └─ p3-state-machine-v0.2.svg                ← 状态机关键图（v0.2，继续有效）
├─ mockups/
│  ├─ skin-shell-v0.3.html                     ← v0.3 可切换皮肤原型（单文件；同一 DOM/交互）
│  ├─ _v03_src/                                ← v0.3 生成/自检源（build-skins.mjs、check-skin-shell.mjs）
│  ├─ p3-review-board-v0.2.html                ← v0.2 评审看板（O1/O2 等条目以 v0.3 为准）
│  ├─ direction-a-ink.html / direction-b-studio.html / direction-c-instrument.html  ← v0.1 三方向原型（历史对照）
│  └─ _src/                                    ← v0.1 原型生成源与自检脚本（README、base.css、body.html、shared.js、theme-a/b/c.mjs、build.mjs、check-mockups.mjs）
└─ screenshots/
   ├─ skin-v0.3-*.png                          ← v0.3：A/B/C 的 turn/thinking、评审条切换、设置皮肤选择器、设置（B）共 9 张
   ├─ p3-review-board-v0.2*.png、p3-state-machine-v0.2.png  ← v0.2 看板截图与状态机图 PNG
   ├─ a-{turn,thinking,won,review,settings,fallback}.png
   ├─ b-studio-{…}.png
   └─ c-instrument-{…}.png                     ← v0.1 三方向 18 张（1440×900）
```

## 已验证（v0.3 本轮实际运行）

| 验证 | 命令 / 方式 | 结果 |
|---|---|---|
| 主题契约校验 | `node docs/design/themes/validate-themes.mjs` | `SUMMARY themes=3 failures=0`；3 皮肤 × 12 项文本/焦点对比度 = 36 项 PASS；muted 2.70/2.61/3.32 标为仅非必要；棋盘/标记读数打印（C 黑子本体 1.07–1.27、edgeLight 3.46；A/B 白子 1.08–1.81 需描边） |
| 皮肤切换/持久化/结构不变自检 | `node docs/design/mockups/_v03_src/check-skin-shell.mjs` | `SKIN_SHELL PASS failures=0`（28 项 OK）：A/B/C 的 `data-skin`、`--accent`（`#B23A2C`/`#2F5BFF`/`#6FD3E8`）、`--muted`（`#746858`/`#667080`/`#8595A8`）、品牌字符、Canvas 像素切换；`five.theme_id` 持久化；刷新保持；未知 `theme=bogus` 回退 `a-ink`；设置皮肤选择器 3 项且当前选中；切换后场景不变、DOM 331/331/331 节点、5 卡、46 按钮不变；`runtimeErrors=0` |
| 皮肤原型生成 | `node docs/design/mockups/_v03_src/build-skins.mjs` | 写出 `mockups/skin-shell-v0.3.html`；Canvas 渲染配置由三份 theme JSON 的 `tokens.board` 生成（单一来源）；CSS 由三套参考样式按 `body[data-skin]` 作用域生成 |
| 皮肤原型截图 | Chrome headless 1440×900（URL `?scene=…&theme=…` 与 CDP 设置页） | 9 张 `screenshots/skin-v0.3-*.png` 全部生成并人工目检（A/B/C 与原方向观感一致；A 辅助文字按 v0.3 token 略深） |
| 文档/链接/JSON | Node 检查 v0.3 文档、主题契约、themes README、设计 README 的本地链接；控制字符扫描；重复构建 | 相对链接全部存在（design README 19、v0.3 文档 12、主题契约 5、themes README 3）；5 个 JSON 可解析、无 BOM；控制字符 0；报告索引链接存在（v0.3 报告 11、README 7）；v0.1 三份 HTML 哈希未变（`14D5F4E8A91E`/`AF26793004C1`/`D5FBDD70DC6D`）；`skin-shell` 重复构建 `SKIN_BUILD_IDENTICAL`（SHA256 前缀 `BB03B9053248`）；自检 `BAD=0` |
| v0.2 既有证据（沿用） | schema sha256 比对、`node protocol/validate-fixtures.mjs`、28 项字段断言、live 只读核对、看板 CDP 检查 | 全部保留：schema `805bc128…fca634`；fixtures `valid=48 golden=48 invalid=25 passed=75 failed=0`；看板 18 链接/8 锚点/`runtimeErrors=0` |

**未验证（属于 P3 实现/验收）**：真实 Web 工程与主题加载器、浏览器 localhost 安全（Origin/token）实测、Tauri/WebView2 内渲染、Playwright E2E、读屏（NVDA）、Windows 缩放 125%/150%/200%、3D spike、性能基准。本轮未安装任何依赖、未安装 Rust、未改 five 实现/协议/规则、未 push。

## 边界与仓库状态

- 本轮只新增/更新 `five/docs/design/`（v0.3 文档、`theme-contract-v1.md`、`themes/`、`mockups/skin-shell-v0.3.html`、`_v03_src/`、截图、本 README）与 `_team/reports/five-p3-ux/` 索引报告；**未改 v0.1/v0.2 历史文档与原型**、未改生产前端/协议/规则/旧 UI/`docs/architecture/`。
- 当前 `five` 仓库在 `feat/p2-service-protocol` 分支、HEAD `09e1e1a`；`docs/architecture/`、`docs/design/` 为未跟踪状态；**未切分支、未提交、未 push、未改 remote**。
- 三套皮肤/界面中的示例数值（1.8s、4,860、E8/J8/J9、建议 H8 等）均为**示意**；真实实现只显示协议/引擎返回字段，缺失即隐藏。v0.3 皮肤原型已把设置页最明显的示意项（难度档、上限、模型名、规则选项）改为与 P2 一致的示例（三档+自定义、上限 60,000/1–64/线程 4、uniform-v1 可用/nn-preview 不可用），但权威仍是 `hello` 运行时值与 v0.2/v0.3 文档。
- 安装/引入依赖（npm 包、Rust、Playwright、Electron、字体内置等）均需经 Chief/用户同意；本轮未安装、未改环境。

## 下一步

1. 用户按 v0.3 §0 做最小确认（S1–S4），其余沿用 v0.2（S5）。
2. 设计侧：把 Theme/Token 契约 v1 冻结为 v1.0（含组件 token → CSS 变量生成规范、三套皮肤无障碍验收清单）；如实机发现 C 黑子/A-B 白子可读性不足，按契约 §8 增强并重跑校验。
3. 前端 + C++ 系统：P3a 首周先补 WS 安全（仅 127.0.0.1、Origin 校验、每次启动随机 token）与最小 E2E；前端建 `five/web/`（Vite + TS + Canvas 2D）与本地静态服务/启动器，接入 theme JSON → CSS 变量 + CanvasTheme，再跑真实 `five_server` 主链路。
4. P3b 按 v0.2 §4.2（悔棋/提示/复盘/完整 a11y/音效/字体/Tauri 打包）；3D 按 v0.2 §5 待 P3 验收后 spike。
5. 与 C++/前端开工时确认 1 个文档空白（同 v0.2）：AI 搜索 `outcome=error` 后当前实现会补 `state(ai_turn)`，`protocol-v1.md` 未单列；UI 已按"容忍两种、缺 state 则 `get_state` 对账"设计。
