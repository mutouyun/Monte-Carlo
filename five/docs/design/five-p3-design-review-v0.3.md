# five · P3 设计评审包 v0.3（皮肤化修订版）

> 状态：**待用户评审 / 最小确认，不是定稿** · 日期：2026-12-27
> 基线：协议 v1 canonical schema **revision 1.0.1**（sha256 `805bc128b01c96f62f368f4dac92c69e4cd895eeb7b363ef289b60c343fca634`）；P2 交付头 `09e1e1a`（`feat/p2-service-protocol`）；前端消费端需求 v0.4。
> 上一版：v0.2（协议对齐版）与 v0.1（三方向视觉稿）。**本版只改"皮肤/主题 + P3a 交付形态（本地 server + 浏览器 localhost）"相关部分；协议对齐、状态/文案、P3b 功能、3D 评估与 v0.2 一致。**
> 依据：用户新指示"三个方案都挺漂亮，是否以皮肤方式加载；整体一套框架，再多套皮肤"；用户认可的 P3a "本地 server + 浏览器 localhost" 方案；Chief 的 P3a 安全补充（仅 `127.0.0.1`、Origin 校验、每次启动随机 token）。
> 配套：主题契约 [`theme-contract-v1.md`](./theme-contract-v1.md)、三套皮肤 token [`themes/`](./themes/)、可即时切换的皮肤原型 [`mockups/skin-shell-v0.3.html`](./mockups/skin-shell-v0.3.html)、v0.2 评审包 [`five-p3-design-review-v0.2.md`](./five-p3-design-review-v0.2.md)。
> 性质：设计评审包。**不改 five 实现/协议/规则；不安装依赖；不安装 Rust；不 push；不读/打印密钥。**

---

## 0. 最小待用户确认项（先看这里）

> 用户已明确希望"一套框架 + 多套皮肤"；本版据此把 A/B/C 全部做成内置皮肤。下面只需最小确认（其余 v0.2 待拍板项延续，见 §1.3）。

| 编号 | 需确认 | 推荐默认 | 影响 |
|---|---|---|---|
| **S1 / O1′** | **三套都内置、默认用 A 墨韵 Kaya**，是否接受？ | **接受**：A `a-ink` 为默认；B `b-studio`、C `c-instrument` 同为首批内置皮肤，可随时切换。不再做"三选一" | 默认观感、首次启动第一印象；三套都保留后不再丢失 B/C |
| **S2 / O2′** | 切换入口、持久化与"跟随系统" | **设置 → 通用与外观 → 皮肤**（A/B/C 单选）；**即时生效**、不用新开对局、不改对局/协议；存 `localStorage["five.theme_id"]`，默认 A，未知/失效回退 A；**P3 不做"跟随系统自动切皮肤"**（A/B 浅色、C 深色；将来可做每皮肤 light/dark 变体）；原型底部快捷切换仅供评审/开发 | 用户首次切换路径与"下次打开还是我的皮肤"；不自动切可避免系统深色时被强制换成 C 的观感 |
| **S3 / O15′** | P3a 按"**本地 server + 浏览器 localhost**"先行，并补齐浏览器接入前的 WS 安全 | **同意**。P3a = 本地静态服务 + `five_server` 的 WS 协议（浏览器不能走 stdio）；**只绑 `127.0.0.1`、校验 `Origin`、每次启动随机 token** 必须在浏览器接入前由 C++/前端补齐并验证（P2 的 WS 目前无 TLS/无鉴权/不校验 Origin）；P3a **不需要安装 Rust**；Tauri 推迟到 P3b 打包（同一套 Web 资源 + sidecar，另需 O15 的 Rust 安装批准）；Electron 仅作备选 | P3a 能否按用户设想"本地 server + localhost 浏览器直接用"；安全补齐与依赖归属（C++ 服务端 WS 鉴权 + 前端本地启动器）；不阻塞皮肤/前端工作 |
| **S4 / O17** | P3 的皮肤范围 | **P3 只内置三套**，在 P3a 就支持切换/持久化/回退；新增皮肤按契约只加 JSON/资源、不改核心（P4+ 预留）；**不做**用户导入皮肤、主题商店、在线下载；字体内置（A 的衬线）放 P3b 可选（O8） | 避免范围蔓延；为后续新皮肤留好契约 |
| **S5 / O14、O11、O6、O5、O12 延续** | v0.2 其余需拍板项 | **不变**：O14 复盘不做实时分析（`analyze` 未启用）；O11 `hello` 后自动 `new_game`；O6 推荐 A（思考中允许"取消思考并悔棋"；P3a 可先 B）；O5 取消后暂停、不自动重试；O12 浏览器版无自定义标题栏，Tauri 用系统原生标题栏 | 与 v0.2 相同；详见 v0.2 §0 |

> 如果只回一句：**"默认 A，三套都内置，按推荐来"** 即可开始 P3a 设计落地；S3 的安全补齐建议同时批准排入 P3a 首周（由前端与 C++ 系统对齐实现，不在本设计包内改代码）。

---

## 1. 从 v0.2 到 v0.3：变了什么、没变什么

### 1.1 变化

| 项 | v0.2 | v0.3 |
|---|---|---|
| O1 视觉方向 | 三选一（A 推荐，B/C 备选）；未选不能冻结 | **一套框架 + 三套内置皮肤**：`a-ink`（默认）、`b-studio`、`c-instrument`；全部随 P3a 交付并可切换；不再互斥 |
| O2 默认主题 | 跟随系统、浅色回退；深色夜弈派生可选 | **默认皮肤 A**；显式选择并本地持久化；**不做自动跟随系统**；深色由 C 承担；"深色夜弈"不再单列 |
| O8 字体 | P3a 系统回退；P3b 视 O1 决定内置标题衬线 OFL 子集 | 按皮肤各自声明字体资源：A 的衬线标题为 P3b 内置候选（OFL）；B/C 无外部字体；缺省回退链见契约 §4.11 |
| O12 标题栏 | 系统原生标题栏 | 同；补充：P3a 是浏览器 localhost，**不出现自绘窗口控件**；Tauri P3b 用系统原生标题栏 |
| O15 P3 范围与资源 | 批准 P3a 需 + 批准 Rust 安装做 Tauri | **P3a 采用本地 server + 浏览器 localhost**（用户认可）；P3a **不需要 Rust**；新增前置安全项：WS 仅 `127.0.0.1` + `Origin` 校验 + 每次启动随机 token（C++/前端）；Rust/Tauri 仅 P3b 需要 |
| 皮肤/组件 | 三套主题 CSS 只在各自原型里 | 抽成 **Theme/Token 契约 v1** + 三份 token JSON + Schema + 校验脚本 + 可切换原型（同一 DOM/交互） |
| O17 皮肤扩展 | — | P3 只内置三套；新增皮肤走契约（数据，不改核心）；不做导入/商店；远程资源禁止 |

### 1.2 不变（v0.2 结论继续有效）

- **协议对齐与 I1–I10**：全部被冻结协议 v1（schema 1.0.1）覆盖；P3 不改协议；`analyze` 未启用、禁手/Swap2 插件不在 P2/P3、无开局阶段、`get_record` 仅当前会话、AI 迹仅候选；**不做实时分析**（O14）。
- **状态与文案**：取消后暂停、不自动重试；预算耗尽正常落子；`outcome=error` 暂停+重试；G3 悔棋默认语义；提示不落子/不改 `state_version`；错误码映射；断线与重连；全部照 v0.2 §3。
- **v0.1 原型修正清单**（显式 `request_ai`、难度/上限/模型读 hello、Q 不是胜率、规则无插件选项、无实时分析等）照 v0.2 §2.4；v0.3 皮肤原型已把设置面板里最明显的几处（难度档、上限、模型名、规则选项）改为与 P2 一致的示意值。
- **P3b 功能清单**（悔棋、提示、复盘录制数据、完整错误/重连、可访问性完整包、音效、Tauri/Electron 打包、旧 UI 退役说明）与 **3D 评估**（P3 不做；P3 验收后 1–2 天 spike）照 v0.2 §4/§5。

---

## 2. 皮肤化设计（一套框架 + 三套内置皮肤）

### 2.1 一套框架

**同一套** DOM 结构、组件集合与顺序、布局骨架（顶栏 + 棋盘列 + 侧栏）、场景与状态机（v0.1 的 6 个评审场景：轮到你 / AI 思考 / 终局 / 复盘 / 设置 / 回退提示）、交互与快捷键、可访问语义、协议消费逻辑；皮肤只通过 token 改视觉。换肤时**不增删/重排功能元素、不改文案、不改状态**。

- 皮肤包与契约：[`theme-contract-v1.md`](./theme-contract-v1.md)；机器可读 Schema [`themes/theme.v1.schema.json`](./themes/theme.v1.schema.json)；三份 token JSON 见 `themes/`。
- 可切换原型：[`mockups/skin-shell-v0.3.html`](./mockups/skin-shell-v0.3.html)（单文件、无外部依赖）。**同一 DOM 下**底部评审条/设置里切换 A/B/C，或 URL `?theme=a-ink|b-studio|c-instrument&scene=…`；默认 A；`localStorage["five.theme_id"]` 持久化；`?clean=1` 隐藏评审条。
- 证据：切换前后 DOM 节点数 331/331/331、5 张卡片、46 个按钮不变；场景保持 `turn`；三套 CSS 变量（`--accent`/`--muted`）与 Canvas 像素随皮肤切换；刷新后持久化；未知 `theme=bogus` 回退 A；`runtimeErrors=0`（见 §6）。

| A · 墨韵 Kaya（默认） | B · 澄明 Studio | C · 玄夜 Instrument |
|---|---|---|
| ![A 轮到你落子](./screenshots/skin-v0.3-a-ink-turn.png) | ![B 轮到你落子](./screenshots/skin-v0.3-b-studio-turn.png) | ![C 轮到你落子](./screenshots/skin-v0.3-c-instrument-turn.png) |

其他截图：[评审条皮肤切换](./screenshots/skin-v0.3-switcher.png) · [设置→通用与外观→皮肤（C 选中）](./screenshots/skin-v0.3-skin-picker.png) · A/B/C 的 AI 思考场景 `skin-v0.3-{a-ink,b-studio,c-instrument}-thinking.png`。

### 2.2 三套皮肤包（`themes/*.theme.v1.json`）

| 项 | `a-ink`（默认） | `b-studio` | `c-instrument` |
|---|---|---|---|
| 名称 / 方案 | 墨韵 Kaya / `light` | 澄明 Studio / `light` | 玄夜 Instrument / `dark` |
| 强调色 / 胜利色 | 朱砂 `#B23A2C` / 朱红 `#D9412B` | 钴蓝 `#2F5BFF` / 墨绿 `#0E9F6E` | 青 `#6FD3E8` / 黄铜 `#F0B24A` |
| 字体 | 衬线标题 Noto Serif SC；正文 Noto Sans SC；数字等宽 JetBrains Mono | 全无衬线 Noto Sans SC；数字等宽 | 无衬线 + 等宽标签/坐标/数字 |
| 棋盘材质/纹理 | `kaya-wood` 程序化暖木纹 + 深胡桃木外框 + 金线 | `birch-wood` 程序化浅桦木 + 白色窄框 + 点阵工作台 | `ink-slate` 深墨石板 + 青色轮廓光黑子 + 黄铜星位 + 细格线背景 |
| 组件气质 | 描边纸卡、朱砂印章、胶囊导航下划线、宋体标题 | 白色整张面板、细线分隔、胶囊凸起导航、蓝色色块统计 | 暗色玻璃卡、发光下划线导航、读数块、等宽坐标 |
| 是否需要 Canvas 参数 | 是（木纹、棋子渐变、朱砂标记、胜线） | 是（浅木、蓝标记、绿胜利线） | 是（暗盘、黑子轮廓光、青色候选、黄铜胜利） |
| 是否需要外部资源（P3a） | **否**（字体先用系统回退；P3b 可内置衬线 OFL 子集） | 否 | 否 |
| 是否有可选资源 | 有：字体（衬线）候选、可选纸纹（缺失回退） | 可选点阵纹理（现为程序化） | 可选石板纹理（现为程序化） |
| 默认 | **是（唯一默认）** | 否 | 否 |

**"纯换色 vs 需其他参数"结论**：三套**都不是纯换色**——每套都同时带 CSS 语义色/字体/间距/圆角/阴影/动效/组件 token **与** `tokens.board` Canvas 参数（木/石材质、棋子渐变、轮廓光、末手/候选/提示/胜线颜色、坐标字体等）；A 另有字体资源（衬线）这一可选资源；三套都带程序化背景纹理（A 纸纹、B 点阵、C 蓝图纸格）。完整 token 值见三份 JSON；字段语义见契约 §4。

### 2.3 切换入口、持久化与回退（推荐默认）

- **入口**：设置 → 通用与外观 → **皮肤**（A/B/C 单选，分段按钮；原型截图见 `skin-v0.3-skin-picker.png`）。即时生效：不刷新、不需新对局、不取消 AI 思考/提示/复盘；可对局中切换。评审原型底部快捷切换仅用于评审/开发，不要求出现在正式产品 UI。
- **持久化**：`localStorage["five.theme_id"]` = `a-ink` | `b-studio` | `c-instrument`（存 `theme_id`，非显示名）；默认 `a-ink`；写入失败仅本次会话生效，不阻断。
- **首帧**：启动时在首帧前读取并应用（`data-theme`/`data-scheme`/`color-scheme` + CSS 变量 + Canvas 主题），避免先闪默认再切；登录/清除数据后回默认 A。
- **回退**：未知/无效/损坏 theme → 回退 A（契约 §5）；可选资源缺失 → 字体回退链/纯渐变，不阻塞；`prefers-reduced-motion` 与用户"动效关"优先。
- **不进入协议**：皮肤偏好不发送给引擎、不写入 `GameRecord`、不改变 `state_version`，不复制任何规则（Theme 契约 §3）。

### 2.4 无障碍 / 对比度 / 黑子可读性（逐皮肤检查）

**自动校验**：`node docs/design/themes/validate-themes.mjs` → `SUMMARY themes=3 failures=0`（3 皮肤 × 12 项文本/焦点对比度 = 36 项全部 PASS；详见契约 §8 与 `themes/README.md`）。

- **文字/焦点**：三套的 `text.primary`、`text.secondary`（对面板与应用底色）、`accent.primary`、`text.onAccent`、`state.warningText`、`state.ok/danger/info`（指示）、`focus.ringColor` 全部达到阈值（正文 ≥4.5，UI/焦点 ≥3）。`text.muted` 三套分别为 2.70 / 2.61 / 3.32，**仅用于非必要标签**（契约明确禁止其承载必要信息）。
- **A 修正**：v0.1 A 的辅助文字 `#7A6E5E` 对应用底色仅 4.23:1 → v0.3 token 改为 `#746858`（面板 5.04 / 应用底色 4.62）；可切换原型已同步，v0.1 历史截图保留原值。
- **白子在浅盘（A/B）**：白子本体对盘面亮部只有 1.30（A）/ 1.08（B）:1，可读性来自 `stroke` + 阴影 → **描边/阴影为必需，不得移除或弱化**。B 的白色窄框棋盘需在低对比屏复测。
- **C 暗盘黑子（重点）**：黑子本体 `#222D3A` 对盘面 `#101923→#223244` 仅 1.07–1.27:1；**可读性完全依赖 `stones.black.edgeLight`（青蓝轮廓光，`rgba(130,210,240,0.55)`；对盘面亮部 3.46:1）与 `rim`**。契约把 C 的 `edgeLight` 列为必须非空；P3 实机（WebView2、不同亮度/核显）必须复测；若仍不足，优先加强轮廓光/内描边，而不是把黑子整体提亮到与白子混淆。C 的白子/标记对比充足（白子 16.12；末手/候选/胜利 9.43/10.26/9.43；提示 8.82；禁手 7.49）。
- **标记不靠颜色**：末手=点+环；候选=环+数字；提示=环+光环；胜=五子环+连线+结果文案；禁手=×+原因。A 的红色末手/候选/胜利线与木底对比只有 2.16–2.90:1，因此**环/光晕、形状与文案冗余为必需**（B 的胜利线 2.64 同理）。
- **其余**：焦点环 2px + 2px 偏移 + 双环（`ringColor` + `haloColor`，环色对面板/底色 ≥3）；reduced-motion 折叠全部位移动画/胜线绘制/循环点；`color-scheme` 随皮肤（C 为 dark，系统控件/滚动条一致）；命中区域与键盘操作不因皮肤改变。

---

## 3. 与冻结协议 v1 / 前端 v0.4 的对齐（延续 v0.2）

- **I1–I10 全部被 schema 1.0.1 覆盖**（胜因/禁手、合法点、搜索 purpose、统计/能力、取消/超时、hello 驱动设置、错误、记录、新局面/执子、版本/重连）；P2 范围受限项如实标注（`analyze`、禁手插件、开局阶段、全根 visits、跨会话记录）。详见 v0.2 §2.2。
- **G3 悔棋**：默认撤销人类最近一手及其后所有着法；思考中支持（`superseded` 先于响应，`applied_plies=1`）；无人类着法 `no_human_move`；终局可悔；UI 可禁用但协议允许——O6 仍推荐 A，P3a 可先 B。
- **取消/预算/错误**：取消=不落子回 `ai_turn`（`state_version+1`）；预算耗尽 `completed` 正常落子；`outcome=error` 暂停+重试（实现会补 `state(ai_turn)`；`protocol-v1.md` 未单列，UI 容忍并用 `get_state` 对账）。
- **v0.1 原型的协议修正**：显式 `request_ai`；难度仅 easy/medium/hard（high/master 属 P4）；limits/模型/规则来自 hello；复盘不做实时分析；Q 是引擎 Q 值不是胜率；深度为上限语义；`new_game` 即新会话。v0.3 皮肤原型的设置页已把"大师/m1-v0.2/上限 30,000/线程 8/连珠/Swap2"等示意项替换为与 P2 一致的示例（三档 + 自定义、上限 60,000/1–64/线程 4、uniform-v1 可用 / nn-preview 不可用），但**字段值仍为示意，权威仍是 hello 运行时返回值与 v0.2/v0.3 文档**。
- **皮肤改动不触碰协议**：没有新增/修改命令或事件；主题偏好不进入 `hello`、`state`、对局记录或训练数据；UI 仍只依赖协议、不复制规则（v0.2 §2.3）。

---

## 4. P3 范围评审（v0.3 更新）：P3a / P3b 与依赖

> P3 完整验收 = P3a + P3b。与 v0.2 相比，**P3a 加入皮肤框架与"本地 server + 浏览器 localhost"交付形态**；P3b 不变。

### 4.1 P3a —— 2D 主链路 + 三套内置皮肤 + 本地 localhost 交付

**目标**：在冻结协议 v1 上，用本地 server 启动 Web 前端，浏览器打开 `http://127.0.0.1:<port>/` 即可完成"打开 → 选皮肤（默认 A）→ 下完一局"；所有显示来自真实协议数据，无示意值。

- **交付形态（用户已认可）**：
  - 本地启动器/脚本启动：① 静态 Web 资源（`five/web` 构建产物）；② `five_server` 的 WS 协议服务（仅 `127.0.0.1`）；浏览器打开 localhost 页面；页面只通过 WS 消费协议。开发期可用 Node 静态服务（+ WS 代理）；正式版是否把静态托管并入本地服务/启动器，由前端与 C++ 后续决定。
  - **安全前置（必须，浏览器接入前）**：WS 只绑定 `127.0.0.1`；增加 `Origin` 校验；每次启动生成随机 token 由本地启动器注入/校验。P2 的 WS 目前无 TLS/无鉴权/不校验 Origin，**不可直接暴露给浏览器**；该补齐需前端与 C++ 系统对齐（不是本设计包改代码；建议 P3a 首周完成并验证）。
  - **UI 不处理密钥**：token 由启动器 → 页面传输层自动使用/握手，UI 不显示、不写入错误消息/URL 分享文本/日志/截图；授权失败给用户可操作文案（见 §4.3）。生产版本不将 WS 暴露公网；P3b 的 Tauri 壳内用 stdio sidecar（不开端口），同一 Web 前端与 `Transport` 抽象可切换。
- **主链路功能**（同 v0.2 P3a）：`hello` 入库能力/规则/引擎/模型/难度/limits/feature_flags → 自动 `new_game` → `state@1`；Canvas 2D 棋盘（geometry/cells/last_move/move_history/legal_moves）；悬停/点击 `make_move`（`expected_version`、pending、失败对账）；`ai_turn` 自动 `request_ai`；思考卡（真实字段、深度上限语义、候选条）；取消 → 暂停态（让 AI 继续走/悔棋）；预算耗尽正常落子；`outcome=error` 暂停+重试；回退提示；终局（`state.result`/`game_over` 幂等、胜线仅取 `winning_cells`、`reason` 未知降级、foul 预留）；新对局设置（规则 `config_schema`/presets、执子、难度、最高级参数范围、模型/引擎来自 hello，新局生效）；基础断线/重连/会话失效；2D 令牌与基础 reduced-motion。
- **皮肤框架（本版新增，P3a 内）**：Theme/Token v1 加载器（theme JSON → CSS 变量 + CanvasTheme）；三套内置皮肤 `a-ink`（默认）/`b-studio`/`c-instrument`；设置 → 通用与外观 → 皮肤即时切换；`localStorage["five.theme_id"]` 持久化；首帧前应用；无效/未知回退 A；切换不改布局/交互/协议/状态（契约 §3）；对比度校验通过（§2.4）。
- **明确不做（P3a）**：悔棋、提示、完整复盘/上一局缓存、完整 a11y 包（读屏/缩放全量验证）、音效、字体内置、Tauri/Electron 打包、3D、实时分析、用户导入皮肤/主题商店。

**P3a 建议验收（在 v0.2 基础上增加）**

1. 本地启动器 → 浏览器 `http://127.0.0.1:<port>/` 打开：hello → 自动新局 → 执黑下完一局 → 结果 → 再来一局 → 换执白（AI 先手）→ 设置改难度/时间后新局 `effective_search` 与界面一致（真实 `five_server`）。
2. 取消/继续 3 次不错乱；注入 `outcome=error`、`version_conflict`、`search_in_progress`、断线可恢复。
3. **安全**：非 `127.0.0.1` 访问被拒；错误 `Origin` 被拒；无/错 token 被拒；重开启动器后 token 更换；页面/日志/错误中不出现 token；P3a 验收记录该测试（由前端+C++ 完成，设计只列要求）。
4. **皮肤**：A/B/C 即时切换、不刷新、不改对局/场景/焦点顺序/DOM 功能元素；刷新保持；清存储回 A；未知 ID 回退 A；三套颜色/Canvas 均正确；`validate-themes` 0 failures；截图（1440×900）与 1100×760 紧凑断点。
5. 协议 schema 校验全程 0 invalid；E2E 覆盖上述主路径；界面无假数据。

### 4.2 P3b —— 完整 P3（v0.2 延续）

- 悔棋（G3 全语义：默认 2/1 手、显式 `plies`、思考中 `superseded`（O6=A）、终局悔棋、`no_human_move`/`ply_count`、响应 state 去重、失败对账）。
- 提示（hint）：请求/取消/结果/按此落子/忽略/被落子 superseded/错误；与 AI 搜索互斥。
- 复盘（录制数据，O14 不做实时分析）：`get_record` 当前会话 + 切新局前缓存上一局；回放/棋谱/结果/规则/引擎/模型/`search_stats`/AI 着法录制 trace；可选 JSON 导出；无记录空状态。
- 完整状态与文案（v0.2 §3 全表）；能力开关；错误码本地化；断线重连/会话失效。
- 可访问性完整包：键盘全流程、Canvas 的 DOM 镜像（225 点 + aria-label + 焦点框）、读屏播报、对比度、非颜色编码、reduced-motion、模态 inert/focus trap、Windows 125%/150%/200% 缩放；**三套皮肤分别验证**。
- 音效（O3）、A 的衬线字体内置子集（O8）、可选深色/每皮肤变体（如需）。
- 桌面壳：**Tauri**（需 O15 批准在 D: 安装 Rust；系统原生标题栏）或 Electron 备选；同一 Web 资源 + `five_server` sidecar（stdio）；打包/冷启动/内存/WebView2 实测；旧 Qt/GDI 退役说明。
- E2E/回归/截图基准（三套皮肤核心页面各留图）；Playwright（或等价）覆盖。
- 明确不做：在线/账号/排行/观战/移动端/实时分析/开局规则/3D/用户自定义皮肤与主题商店/多局服务端历史。

### 4.3 本地 server + 浏览器 localhost：UI 连接态与文案（设计侧建议）

> 传输错误/鉴权字段的最终形状由前端与 C++ 在 P3a 安全补齐时定义；这里只规定 UI 呈现与文案，UI 不读取/显示 token。

| 状态 | UI 呈现 | 文案（建议） |
|---|---|---|
| 启动连接中 | 品牌 + 加载态；不显示假棋盘 | “正在连接本机引擎…” |
| `hello` 成功、等待自动新局 | 短暂加载态 | “正在准备棋盘…” |
| 授权失败（无/错 token、Origin 被拒） | 错误卡 + [从启动器重新打开] [重试] [详情（不出 token）]；不进棋盘 | “无法连接本机引擎：授权失败。请从启动器重新打开界面。” |
| 端口/服务不可用（引擎未启动/WS 关闭） | 错误卡 + [重试]；说明启动器 | “无法连接本机引擎，请确认已通过本地启动器启动。” |
| 断线（运行中） | 对局暂停、变暗锁定 + 覆盖层；重连后 `hello → get_state` 按 phase 恢复（v0.2 §3.7） | “连接已断开，正在重连（第 n 次）…” / “已重新连接。” |
| 会话失效（服务重启） | 提示对局不可恢复；已缓存记录仍可复盘（P3b） | “当前对局已失效（引擎可能已重启）。” |
| 安全旁注（仅开发构建可见） | 本机开发连接提示 | “本机连接（127.0.0.1）· 请勿在共享环境中暴露端口” |

- 浏览器版没有自绘窗口标题栏（O12）；页面标题只显示应用名/当前皮肤名，不显示 token。
- 正式版不允许把 WS 暴露到 `0.0.0.0`/公网；不允许远程加载字体/纹理/主题（契约 §4.11）；Tauri 版使用 stdio 后这些安全项不被弱化。

### 4.4 依赖与环境（v0.2 基础上更新）

| 依赖 | 状态（实测/已知） | P3a 需要 | P3b 需要 |
|---|---|---|---|
| 协议 v1 / schema 1.0.1 / 前端 v0.4 消费端 | 就绪（sha `805bc128…`；client/mock/canonical 在 `_team/reports/five-p2-frontend/`） | 直接复用/移植 | 同 |
| `five_server` | P2 已构建；stdio + WS（WS 仅 Windows；P2 WS **无鉴权/不校验 Origin**） | **需补**：仅 `127.0.0.1`（已有）+ `Origin` 校验 + 每次启动随机 token；随后浏览器 WS 接入（C++/前端） | Tauri sidecar（stdio）打包 |
| Node / npm / pnpm | Node 24.13.1、npm 11.8.0、pnpm 12.29.0 已装 | 建 `five/web/`（Vite + TS + Canvas 2D）；**如需新增 npm 依赖须经 Chief/用户同意** | 同 |
| 本地静态服务/启动器 | 无现成；可先 Node 静态服务（+ 可选 WS 代理）或并入本地启动器 | 需实现（前端；开发脚本/一键启动） | Tauri 壳托管 Web 资源 |
| Chrome / Edge / WebView2 | Chrome 159、Edge 159、WebView2 Runtime 159 已装 | Chrome 开发/headless（Edge headless 已知退出 1002） | WebView2 内实测 |
| Playwright | **未安装** | 可用无依赖 CDP/Chrome headless 兜底；如需安装须批准 | E2E 建议安装（批准后，优先 channel chrome/msedge） |
| Rust / rustup / cargo | **未安装**；MSVC/Windows SDK 已就绪；C: 约 13.4 GB | **不需要** | Tauri 需先获批安装（建议 D:）；否则 Electron 备选（未装，需 npm 安装） |
| 字体 | 本机有 Noto Serif/Sans SC；目标机不保证 | 三套先系统回退（A 的衬线观感依赖候选字体） | A 可内置 Noto Serif SC 子集（OFL，粗估 +1–4 MB，待实测） |
| 3D | 无资源；本机 Intel 核显 | 不需要 | 不在 P3b；P3 验收后按 v0.2 §5 条件 spike |

---

## 5. 3D 可选评估（v0.2 延续，O13 不变）

**P3 不做 3D**；P3 验收后先做 1–2 天技术 spike 再决定。收益、粗估成本（spike 1–2 人日、Renderer MVP 8–15 人日、打磨 10–20 人日、资产 3–10 人日；包体 +5–20 MB）、风险与触发条件见 v0.2 §5，均标注为假设。3D 若立项，将复用本契约的 `board.material/wood/stones` 语义映射为 3D 材质/灯光 token，仍不改协议/规则/状态，并保持 2D 回退与 DOM 无障碍镜像；3D 不进入 P3 验收。

---

## 6. 验证与证据（v0.3 本轮实际运行）

| 验证 | 命令/方式 | 结果 |
|---|---|---|
| 主题契约校验 | `node docs/design/themes/validate-themes.mjs` | `SUMMARY themes=3 failures=0`；3 皮肤 × 12 项文本/焦点对比度 = 36 项 PASS；输出 muted/棋盘/标记建议读数（§2.4） |
| 皮肤切换/持久化/结构不变自检 | `node docs/design/mockups/_v03_src/check-skin-shell.mjs` | `SKIN_SHELL PASS failures=0`（28 项 OK）：三皮肤 `data-skin`/`--accent`/`--muted`/品牌字符/Canvas 像素切换；持久化与重启保持；未知 `theme=bogus` 回退 A；设置皮肤选择器 3 项且当前选中；切换后场景/DOM 结构不变（331/331/331 节点、5 卡、46 按钮）；`runtimeErrors=0` |
| 皮肤原型生成 | `node docs/design/mockups/_v03_src/build-skins.mjs` | 写出 `mockups/skin-shell-v0.3.html`（105,314 B）；Canvas 主题来自三份 theme JSON 的 `board` token；CSS 由三套参考样式按 `body[data-skin]` 作用域生成 |
| 截图 | Chrome headless 1440×900（A/B/C 的 turn、thinking；设置对弈页；评审条切换；皮肤选择器） | 9 张 `screenshots/skin-v0.3-*.png` 已生成并人工目检（A/B/C 画面与原方向一致；A 辅助文字按 v0.3 token 略深） |
| 文档/资源链接 | Node 检查 v0.3 / 契约 / themes README 的本地链接；JSON 解析 | 见 README v0.3 验证记录；`validate-themes` 已解析三份 JSON 与 schema |
| 既有 v0.2 验证 | schema 哈希/`validate-fixtures`/字段断言/live 事实/看板链接与渲染 | 全部沿用；本轮未改协议/规则/实现（见 v0.2 §6 与 README） |

**未验证（属于 P3 实现/验收）**：真实 Web 工程与 skin loader、浏览器 localhost 安全（Origin/token）实测、Tauri/WebView2 内渲染、Playwright E2E、读屏（NVDA）、Windows 缩放 125%/150%/200%、3D spike、性能基准。本版未安装依赖、未改 five 实现/协议/规则、未 push。

---

## 7. 下一步

1. 用户最小确认（§0）：默认 A、三套都内置、切换入口/持久化/不跟随系统、P3a 本地 server + 浏览器 localhost 及 WS 安全补齐、P3 只内置三套。
2. 设计侧：按确认结果把 Theme/Token 契约 v1 冻结（标记为 v1.0）；补组件清单（含组件 token → CSS 变量生成器规范）与三套皮肤的无障碍验收清单；如实机发现 C 黑子/ A-B 白子可读性需加强，按契约 §8 调整并重跑校验。
3. 前端 + C++ 系统：P3a 首周先做 WS 安全补齐（`127.0.0.1`、`Origin`、随机 token）与最小 E2E；前端建 `five/web/`（Vite + TS + Canvas 2D）与本地启动器/静态服务，接入 theme JSON → CSS 变量 + CanvasTheme；随后接真实 `five_server` 跑主链路。
4. P3b 按 v0.2 §4.2 推进（悔棋/提示/复盘/完整 a11y/音效/字体/Tauri 打包）；3D 待 P3 验收后按 v0.2 §5 spike。
5. 与 C++/前端开工对齐 1 个文档空白（同 v0.2）：AI 搜索 `outcome=error` 后当前实现会补 `state(ai_turn)`，`protocol-v1.md` 未单列；UI 已按"容忍两种，缺 state 则 `get_state` 对账"设计。

---

## 附录 · 文件清单

| 文件 | 说明 |
|---|---|
| `docs/design/five-p3-design-review-v0.3.md` | 本文档（P3 设计评审包 v0.3，皮肤化修订 + 本地 localhost P3a） |
| `docs/design/theme-contract-v1.md` | Theme/Token 契约 v1（硬约束、token 规范、加载/切换/回退、无障碍、版本、P3 范围） |
| `docs/design/themes/{a-ink,b-studio,c-instrument}.theme.v1.json` | 三套内置皮肤完整 token（语义色/字体/间距/圆角/阴影/动效/焦点/背景/棋盘/组件/资源/回退） |
| `docs/design/themes/theme.v1.schema.json` | 主题 JSON Schema（draft 2020-12；`$id=urn:five:theme:v1`） |
| `docs/design/themes/validate-themes.mjs` | 零依赖校验脚本（字段/类型/回退/对比度/棋盘可读性建议） |
| `docs/design/themes/README.md` | 皮肤包说明、使用方式与校验结果 |
| `docs/design/mockups/skin-shell-v0.3.html` | 可切换皮肤原型（同一 DOM/交互；A 默认；URL `?theme=`；`localStorage["five.theme_id"]`） |
| `docs/design/mockups/_v03_src/{build-skins.mjs,check-skin-shell.mjs}` | 皮肤原型生成与自检脚本（可选设计工具，零 npm 依赖） |
| `docs/design/screenshots/skin-v0.3-*.png` | A/B/C turn/thinking、评审条切换、设置皮肤选择器、设置（B）共 9 张 |
| `docs/design/five-p3-design-review-v0.2.md`、`five-ui-direction-v0.1.md`、`mockups/direction-*.html`、`tokens.recommended.v0.1.json` | 历史版本（v0.2 协议对齐结论继续有效；v0.1 视觉原型保留作对照） |

> 本轮只新增/更新 `five/docs/design/` 与 `_team/reports/five-p3-ux/` 下的设计文件；未改 v0.1/v0.2 历史文档与原型，未改生产前端/协议/规则/旧 UI/`docs/architecture/`；`five` 仍在 `feat/p2-service-protocol` @ `09e1e1a`，`docs/design/` 未跟踪，未提交/未 push。
