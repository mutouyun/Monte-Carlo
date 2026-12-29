# five · 内置皮肤包（Theme/Token Contract v1）

> 三套内置皮肤（**P3a 已确认**）：`a-ink`（**默认**，墨韵 Kaya）、`b-studio`（澄明 Studio）、`c-instrument`（玄夜 Instrument）。
> 规范：[`../theme-contract-v1.md`](../theme-contract-v1.md) · Schema：[`theme.v1.schema.json`](./theme.v1.schema.json) · 评审：P3 设计评审包 v0.3。
> 皮肤只改视觉（CSS 变量 + Canvas 主题 + 可选资源）；**不改布局结构、交互、协议、状态机；除品牌标记字符 `brandMark.glyph` 外不改文案**。
> **P3a 落地修订（2026-12-27）**：A 的棋盘 token 升 `1.0.1`；B/C 棋盘值先升 1.0.1，随后组件文本色补丁升 **1.0.2**。以上均只调整值（字段集/schema 不变）：A/B 的候选环与序号、胜线/胜环、白子描边；C 的黑子 `rim`/`edgeLight`、候选软环/软序号；B/C 另修 4 个组件文本色。随后按 Chief F4 拍板，三套统一升 **`1.1.0`**并新增可选字段 **`components.brandMark.glyph`**（A=`五`、B/C=`5`，缺省回退`五`；仅品牌标记允许随主题变化）。可执行参数、绘制规则与前后对比见 [`../../../../../_team/reports/five-p3-ux/p3a-theme-remediation.v1.json`](../../../../../_team/reports/five-p3-ux/p3a-theme-remediation.v1.json)（报告目录）。默认 `a-ink` 不变。

## 文件

| 文件 | theme_id | 名称 | scheme | 默认 | 说明 |
|---|---|---|---|---|---|
| `a-ink.theme.v1.json` | `a-ink` | 墨韵 Kaya | light | **是** | 暖木/宣纸/朱砂；衬线标题（P3b 可内置 OFL 子集，缺省回退宋体/思源）；`glyph=五`；v1.1.0 |
| `b-studio.theme.v1.json` | `b-studio` | 澄明 Studio | light | 否 | 白工作室/冷灰/钴蓝；整张白面板、点阵背景；无外部资源；`glyph=5`；v1.1.0 |
| `c-instrument.theme.v1.json` | `c-instrument` | 玄夜 Instrument | dark | 否 | 墨蓝暗盘/青色数据/黄铜胜利；黑子依赖青蓝轮廓光（`edgeLight`）；`glyph=5`；v1.1.0 |
| `theme.v1.schema.json` | — | JSON Schema（draft 2020-12，`$id=urn:five:theme:v1`） | — | — | 结构化约束（含可选 `components.brandMark.glyph`：string、1–4 个非空白字符、default“五”）；零依赖校验脚本做了更细的必填/类型/对比度/glyph 检查 |
| `validate-themes.mjs` | — | 零依赖校验脚本 | — | — | 字段/类型/回退/对比度/棋盘可读性建议；`--json` 可输出机器可读结果 |

## 校验（设计期，非生产构建）

```powershell
cd D:\Develop\github\Monte-Carlo\five\docs\design\themes
node validate-themes.mjs
# 期望最后一行：SUMMARY themes=3 failures=0
```

当前实际结果（2026-12-27）：

- 3 套皮肤 × 12 项文本/焦点对比度 = **36 项 PASS**，`SUMMARY themes=3 failures=0`。
- 三套 `v1.1.0`：`brandMark.glyph` = `五` / `5` / `5`；校验脚本会打印 `brandMark.glyph` 并核对内置值。
- `text.muted` 三套分别为 2.70 / 2.61 / 3.32（低于 4.5）→ 契约规定**仅用于非必要标签**，不得承载必要信息。
- 棋盘/标记建议读数（脚本按 token 计算，不设硬阈值；形状/文字冗余与必需描边/轮廓光为硬约束）：

| 皮肤 | 黑子本体/盘面亮部 | 白子本体/盘面亮部 | 可读性关键 | 末手 / 候选 / 胜利线（对盘面基色） | 提示 / 禁手 |
|---|---|---|---|---|---|
| `a-ink` | 10.20 | **1.30** | 白子 `stroke` + 阴影必需 | 2.60 / **3.28** / **3.07**（末手对木底为代理值；点在棋子上，环/点双色） | 3.02 / 4.09 |
| `b-studio` | 11.71 | **1.08** | 白子 `stroke` + 阴影必需 | 4.03 / 4.03 / **3.91**（末手同上） | 4.77 / 5.13 |
| `c-instrument` | **1.07** | 11.88 | **黑子 `rim` 0.50 + `edgeLight` 0.72 必需**（合成对亮部 3.18 / 5.19） | 9.43 / 10.26 / 9.43 | 8.82 / 7.49 |

- **C 暗盘**：黑子本体对盘面只有 1.07–1.27:1，可读性来自青蓝 `rim` + `edgeLight`；校验脚本硬性要求其 `edgeLight` 非空。v1.0.1 把 `rim` 提到 0.50（合成对亮部 3.18）、`edgeLight` 提到 0.72（合成对亮部 5.19），实机（Chrome / WebView2、不同亮度屏）仍需目检。
- **A/B 浅盘**：白子本体对浅木盘对比低（1.08–1.81），必须保留加粗后的描边与阴影；v1.0.1 的 `white.stroke` 对木盘亮部 A 4.34 / B 4.38（1.5px+ 描边渲染规范见 §8.1）。
- **A 胜线/候选**：v1.0.1 起 `win.color`、候选主环对木底 3.07 / 3.28；候选序号为文本，`text`/`softText` 对木底 4.89 / 4.73（B 5.67 / 5.01）。**末手标记**画在棋子上：A 点/环在白子 4.69、黑子 10.57；B 4.94 / 12.13；C 7.43 / 11.71（按底色择一通道 ≥3:1）。详见契约 §8.1。
- **A 修正**：v0.1 A 的辅助文字 `#7A6E5E` 对应用底色仅 4.23:1；v0.3 token 改为 `#746858`（面板 5.04 / 应用底色 4.62）。v0.3 原型已同步；v0.1 历史截图保留原值。
- 棋盘坐标/网格为装饰性；坐标同时在棋谱/侧栏文本中重复承载，不作为唯一信息载体。

### P3a 绘制上下文校验（新增，v1.0.1）

`validate-themes.mjs` 的棋盘读数是**建议值**；P3a 另加绘制上下文校验（报告目录 `_team/reports/five-p3-ux/scripts/validate-remediation.mjs`）：

```powershell
node D:\Develop\github\_team\reports\five-p3-ux\scripts\validate-remediation.mjs
# 期望最后一行：SUMMARY themes=3 token_overrides=19 before_failures=30 after_failures=0 component_overrides=4 component_before_failures=4 component_after_failures=0
```

- 校验器从 `p3a-theme-remediation.v1.json` 取 `from`/`to`：`from` 还原 v1.0.0 作为 before，`to` 与当前主题文件逐项核对。
- 规则：候选主/软环对木底与亮部 ≥3:1；候选主/软序号（文本）对木底与亮部 ≥4.5:1；胜线/胜环核心对木底与亮部 ≥3:1，黑/白子底色上核心或 `surface.raised` 外衬线至少一条 ≥3:1；末手色点/环在黑白棋子上至少一条 ≥3:1；白子描边合成色对木底/亮部/白子本体 ≥3:1；暗盘 C 的 `rim`、`edgeLight` 合成色对木底/亮部/黑子本体 ≥3:1；提示/禁手与手数数字同样检查。
- 实测：棋盘/标记 v1.0.0 共 30 项不达标（A 12 / B 12 / C 6）→ v1.0.1 **0 项**；组件文本 v1.0.0 共 4 项不达标 → v1.0.2 **0 项**。`validate-themes.mjs` 仍 `SUMMARY themes=3 failures=0`（36 项文本/焦点全 PASS）。
- **组件文本色补丁（B/C 1.0.2；已包含在当前 1.1.0 包内；来源：真实 M0–M2 页面走查）**：B `components.brandTag.color`/`tag.color` `#7A8494→#667080`（品牌副标对标题栏 3.75→4.97、标签对应用底 3.47→4.59）；C `components.brandTag.color` `#6B7C90→#7C8DA0`（临界 4.52→5.68）、`components.moves.plyColor` `#5E6D80→#8595A8`（手数对面板 3.32→5.72，M4 棋谱列表用）。当时 A 无改动仍 1.0.1；现三套统一 1.1.0。
- **末手标记不是木底图形**：它在棋子之上，所以"末手点/木底 2.60"只是代理读数；实机可读性由色点+对比环双色保证（规则见契约 §8.1 与整改规范 `drawing_conventions.lastMove`）。
- 这些是 token/绘制参数层的设计校验结果，**不是** P3a 实机截图、Canvas 渲染、屏幕对比度或无障碍实测结论；M3 实机仍需目检并留截图。

### P3a F4：品牌标记字符 `components.brandMark.glyph`（三套 `1.1.0`）

| 主题 | version | glyph | sha256 | bytes |
|---|---|---|---|---|
| `a-ink` | 1.1.0 | `五` | `c66735d7865e160695820948d83576d795b219c9187661a21ac71086fd2c0a04` | 12,788 |
| `b-studio` | 1.1.0 | `5` | `3019899db01517e44064093c055689c3e697028522784a554ec5f2df22cefcba` | 11,861 |
| `c-instrument` | 1.1.0 | `5` | `ae8a5589ddcb7a2568382da7b3a4b1fa1711c68cbd3b051e771b3b2b88c93349` | 12,947 |
| `theme.v1.schema.json` | — | — | `4a90c4c19ac6cc594556fd5dead7bbc5fe5d8e8e3bf89bee8915cca5c7364534` | 15,868 |

- 字段可选（schema：`type:"string", minLength:1, pattern:"^\\S{1,4}$", default:"五"`）；**内置三套均携带**；缺省/非法时客户端回退 `五`。映射为 CSS 变量 `--five-comp-brand-mark-glyph`（由生成器自动产出）。
- 仅品牌标记允许随主题变化；`document.title` 与其余所有文案不随皮肤变化。前端在 `index.html` 的静态“五”改为读取该字段（`?? "五"`）。本目录不改 `five/web`。
- 校验：`validate-themes.mjs` 对内置三套要求 glyph 存在且为 `五/5/5`；`validate-remediation.mjs` 继续从 `p3a-theme-remediation.v1.json` 核对版本（现三套 1.1.0）。缺省回退由客户端单元测试覆盖（临时删除主题 glyph 验证渲染为“五”）。

## 与原型/实现的关系

- **规范 token（本目录 JSON）**：P3 实现应由此生成 CSS 自定义属性（`--five-*` 命名，见契约 §4.12）与 `CanvasTheme`；同一份 token 同时驱动 DOM/CSS 与 Canvas 2D。
- **v0.3 可切换原型** [`../mockups/skin-shell-v0.3.html`](../mockups/skin-shell-v0.3.html)：
  - 同一 DOM/交互/场景逻辑；三套皮肤通过 `body[data-skin="<theme_id>"]` 作用域样式 + Canvas 配置切换；
  - **Canvas 配置由本目录 theme JSON 的 `tokens.board` 生成**（见 `../mockups/_v03_src/build-skins.mjs` 的 `boardToRender`）；
  - CSS 暂沿用 v0.1 三套参考样式（仅作视觉评审）；A 的 `--muted` 同步为 `#746858`；
  - 持久化 key：`localStorage["five.theme_id"]`（值 = `theme_id`）；默认 `a-ink`；未知/无效值回退 `a-ink`。
- **v0.1 原型**（`../mockups/direction-*.html`）保留为历史视觉对照；其中设置/复盘数据为示意，协议对齐以 v0.2/v0.3 文档为准。

## 新增皮肤（P4+ 预留，P3 不做导入/商店）

1. 复制一份 `*.theme.v1.json`，使用新的 `theme_id` 并满足 `theme.v1.schema.json` 与本契约全部必填 token；填好 `fallbacks` 与 `assets`（P3 只允许系统或随包字体，不允许远程资源）。`components.brandMark.glyph` 可选（1–4 个非空白字符）；省略时客户端回退“五”。
2. 运行 `node validate-themes.mjs`（可临时把新文件加入脚本的 `files` 列表）→ 必须 0 failures；对棋盘/标记读数人工复核。
3. 用 `skin-shell` 或正式前端切到新皮肤做视觉/无障碍/E2E 检查（不改组件与状态机代码）。
4. 登记进内置注册表/清单并在 P3 文档补截图；第三方/不可信皮肤只允许数据，不执行脚本。

## 许可与资源

- 三套当前 `assets.fonts` 均为 `source:"system"`、`files:[]`；A 的 `display`（Noto Serif SC，SIL OFL 1.1）标注为 P3b 可选内置子集候选；任何内置字体/纹理需保留许可文件与来源。
- 程序化纹理（纸纹/点阵/蓝图格线、木纹/桦木纹/石板噪点）无外部资源；若替换为图片纹理，缺失时按 `background.fallback` / `texture.fallback` 回退，不阻塞渲染或对局。
