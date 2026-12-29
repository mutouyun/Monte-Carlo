# five · Theme / Token 契约 v1（皮肤包规范）

> 状态：**v1（2026-12-27），P3a 已确认实施；三套内置包当前均为 `1.1.0`：1.0.1 棋盘值整改、B/C 1.0.2 组件文本补丁、1.1.0 新增可选 `components.brandMark.glyph`（见 §4.10、§8.1、§10）**；作为 P3 前端实现与后续新增皮肤的依据。
> 适用范围：P3 及之后所有 UI 皮肤（2D 先行；3D 为可选渲染，同样消费本契约的材质/棋盘 token 语义，但不在 P3 范围）。
> 基线：协议 v1（schema 1.0.1，sha256 `805bc128…fca634`）、P2 交付头 `09e1e1a`、前端消费端 v0.4；本契约**不修改协议/规则**。
> 机器可读：Schema [`themes/theme.v1.schema.json`](./themes/theme.v1.schema.json)；内置皮肤 [`themes/a-ink.theme.v1.json`](./themes/a-ink.theme.v1.json)、[`themes/b-studio.theme.v1.json`](./themes/b-studio.theme.v1.json)、[`themes/c-instrument.theme.v1.json`](./themes/c-instrument.theme.v1.json)；校验脚本 [`themes/validate-themes.mjs`](./themes/validate-themes.mjs)。

## 0. 一句话

**一套框架，多套皮肤**：同一套 DOM/组件/布局骨架、同一套交互与状态机、同一套协议与规则；皮肤（theme package）只提供视觉 token 与可选资源，由客户端在**不改布局结构、不改交互、不改协议/状态/文案**的前提下即时加载与切换（唯一例外：品牌标记字符 `brandMark.glyph`，见 §4.10）。默认皮肤 **`a-ink`（墨韵 Kaya）**；P3 内置三套：`a-ink`、`b-studio`、`c-instrument`。

**硬约束（契约第 1 条）**：换肤**不得**改变布局结构（组件集合/顺序/显隐规则/焦点顺序/滚动与断点）、交互行为、键盘快捷键、文案与 i18n key、协议消息/字段、状态机、`state_version`、规则判定、AI 搜索行为、对局记录或任何数据；棋盘几何与落子命中不得改变。**唯一例外**：品牌标记字符 `components.brandMark.glyph`（A=五、B/C=5，缺省回退五，见 §4.10）允许随主题变化，且仅此一个文字字符；`document.title`、状态/按钮/提示/错误/菜单/标题等其它文案不得随皮肤变化。可变的只有视觉：颜色、字体、间距/圆角/阴影等密度与修饰 token（在契约范围内）、动效参数、焦点环样式、棋盘材质/标记外观、组件外观 token、可选资源。

---

## 1. 术语与模型

| 术语 | 含义 |
|---|---|
| 皮肤 / Theme package | 一个 `theme_id` + 一组 token + 可选资源的 JSON 包；本契约的加载单元 |
| `theme_id` | 稳定唯一 ID：`^[a-z0-9][a-z0-9-]{1,31}$`；内置：`a-ink`、`b-studio`、`c-instrument`；新增皮肤只能新增 ID，不复用旧 ID |
| `version` | 皮肤自身 SemVer；视觉值变化升 patch/minor，token 语义或必填项变化配合契约主/次版本 |
| `preferred_scheme` | `light` 或 `dark`：该皮肤为哪套明暗方案设计（A/B=`light`，C=`dark`）。不是用户偏好覆盖，客户端据此设置 `color-scheme` 与系统控件外观 |
| Token | 语义化的视觉值；按类别分组（§4），是皮肤影响 UI 的唯一途径 |
| 单一 token 源 | 同一份 theme JSON 同时驱动 **CSS 自定义属性**（DOM/组件样式）与 **Canvas 2D 渲染配置**（棋盘/棋子/标记）；生产实现不得在别处再写一份色值/棋盘参数 |
| 默认皮肤 | 内置注册表中的 `a-ink`；首次启动、无效/未知/加载失败的皮肤、缺失 token 的皮肤一律回退到它 |
| 内置皮肤 | 随 P3 Web 资源一起分发、经校验的三套皮肤；P3 **不支持**用户导入/在线下载/主题商店（契约预留扩展，见 §9） |

**皮肤选择是本地 UI 状态**：不发送给引擎、不写入 `GameRecord`、不改变 `state_version` 或任何协议消息。换肤可在任意时刻（含 AI 思考中、复盘、模态打开时）即时生效，不重新加载页面、不取消搜索、不重置对局。

---

## 2. 包结构与字段

文件名：`<theme_id>.theme.v1.json`（可带同目录资源；资源路径相对主题包或由构建期清单解析）。顶层字段：

| 字段 | 类型 | 必填 | 说明 |
|---|---|---|---|
| `contract` | `"five.theme/v1"` | ✔ | 契约标识；客户端只接受匹配的主契约 |
| `schema_version` | `1` | ✔ | 契约主版本；不匹配 → 拒绝该皮肤并回退默认 |
| `theme_id` | string | ✔ | 见 §1 正则；全注册表唯一 |
| `version` | semver | ✔ | 皮肤版本 |
| `name` | string | ✔ | 显示名（如“墨韵 Kaya”） |
| `name_en` | string | – | 英文名 |
| `preferred_scheme` | `light` \| `dark` | ✔ | 见 §1 |
| `status` | `builtin` \| `optional` \| `experimental` | – | P3 三套均为 `builtin`；未知值按 `optional` 处理 |
| `description` / `tags` | string / string[] | – | 说明与检索标签；不参与逻辑 |
| `tokens` | object | ✔ | 见 §4；未知 token 键忽略（前向兼容） |
| `assets` | object | ✔ | `textures[]`、`fonts[]`（可空）；见 §4.9 与 §6 |
| `fallbacks` | object | ✔ | `missingFont/missingTexture/missingAsset/missingTheme/reducedMotion` 五条策略文本；客户端行为见 §5 |

**未知字段/未知 token 一律忽略**，不得因新增字段崩溃（与协议"未知字段忽略"一致）。**必填 token 缺失**或类型不符 → 该皮肤视为无效，客户端回退默认皮肤并在开发构建记录一次警告；生产环境不弹出阻断。

---

## 3. 契约义务（MUST / MUST NOT）

**MUST**

1. 启动时在**首帧绘制之前**应用已保存皮肤（读取 `five.theme_id`，校验可用性，回退默认），设置 `data-theme`/`data-scheme` 或等效根属性和 `color-scheme`，生成 CSS 变量与 Canvas 主题对象，避免明显闪烁。
2. 同一 `theme_id` 的 CSS 变量与 Canvas 渲染配置来自**同一份 token**（§4.10 的映射）；Canvas 重绘使用当前皮肤 token，切换后同一 ViewModel 立即重绘。
3. 切换皮肤即时生效（可不强制动画；尊重 reduced-motion），**保留**：对局状态、棋盘/侧栏内容、滚动位置（尽可能）、焦点元素与焦点次序、打开的对话框/面板、正在进行的搜索与请求、当前场景（对弈/复盘/设置）、提示/候选/胜线等标记的语义与位置。
4. 持久化到 `localStorage["five.theme_id"]`（值为 `theme_id`，不是显示名）；无效/未知/已移除的 ID → 回退默认 `a-ink` 并覆盖为默认或保留安全值（实现选一，行为需一致）。写失败（隐私模式/存储不可用）→ 仅本次会话生效，不报错阻断。
5. 三套内置皮肤均随 P3 Web 资源分发；皮肤切换入口在**设置 → 通用与外观 → 皮肤**（单选 A/B/C），即时生效并持久化；对局中也可切换。原型评审条里的快捷切换**仅供评审/开发**，不作为正式产品入口要求。
6. 对比度、焦点、动效与颜色冗余满足 §8；每个皮肤都必须单独通过（不能以"默认皮肤通过"代替）。
7. 资源加载失败/缺失时按 `fallbacks` 与 §6 回退（字体回退链、无纹理则仅渐变、忽略缺失可选资源），不得阻塞渲染或对局。

**MUST NOT**

1. 换肤不得增删/重排/隐藏/显示任何功能性 DOM 结构或改变组件集合、信息架构、文案、aria 标签与可访问名、键盘快捷键、焦点顺序、点击/悬停区域（包括棋盘落子命中映射）。**唯一例外**为 §4.10 的品牌标记字符 `brandMark.glyph`；其余文案（含 `document.title`）不随皮肤变化。
2. 不得修改布局网格结构（棋盘区 + 侧栏、顶栏、对话框骨架、断点行为）；间距/侧栏宽度只能取契约允许范围（§4.3）内的密度值；不得用 CSS 隐藏功能入口来"适配"某皮肤。
3. 不得改变协议行为、状态机、请求/事件顺序、`state_version`、规则/胜负/禁手判定、搜索/评估器行为、对局记录或学习数据；不得读取/写入任何密钥；主题资源不得远程加载（P3 默认禁止远程字体/纹理）。
4. 不得把皮肤选择或皮肤数据发送给引擎/写入棋谱；不得在错误消息/日志/截图中暴露任何连接凭据（与主题无关，但同属 UI 边界）。
5. 不得以低对比度"氛围"为由移除焦点环、标记描边/光环、文本替代说明或 reduced-motion 降级。

**MAY**

- 调整：语义色、字体族/字阶、间距密度、圆角、阴影、动效时长/缓动（在契约范围内）、焦点环配色与光晕、背景/棋盘的程序化纹理参数、棋子/标记的渐变与阴影、组件的外观 token（背景/描边/圆角/阴影/文字色等）与可选授权资源（字体/纹理）。
- 在 token 内提供皮肤专属的额外键（被其它皮肤忽略）；组件可读取"未知但有默认"的可选 token。

---

## 4. Token 规范

所有 token 都在 `tokens.*` 下。颜色值为 CSS 可表示的十六进制或 `rgba()` 字符串（棋盘 Canvas 解析同一字符串；主题校验脚本据此计算对比度）。**CSS 自定义属性命名**：`--five-` + 分组路径（`-` 连接，camelCase 转 kebab）例如 `tokens.color.accent.primary` → `--five-color-accent-primary`；Canvas 从同一路径读取。P3 实现可提供生成器一次性把 theme JSON 展开为 CSS 变量表与 `CanvasTheme` 对象；主题切换只替换这一张变量表与对象。

### 4.1 语义色 `tokens.color`

| 路径 | 用途 | 备注 |
|---|---|---|
| `bg.app.base`, `bg.app.glowTop`, `bg.app.glowBottom`, `bg.app.gradientStart/End` | 应用底色、径向光与线性渐变 | 仅背景层 |
| `bg.titlebar` | 顶栏（通常半透明 + 模糊） | 与 `components.titlebar` 配合 |
| `surface.panel`, `panelTop`, `panelBottom` | 卡片/侧栏面板与其渐变 | B 使用整张白色面板（组件 token 区分外观） |
| `surface.raised`, `surface.input`, `surface.scrim` | 浮层、输入、模态遮罩 | 输入控件背景 |
| `text.primary`, `text.secondary`, `text.muted`, `text.onAccent` | 正文主色/辅助/弱化/强调色上的文字 | `muted` **仅用于非必要信息**（契约要求其可低于 4.5:1，但不得承载必要信息） |
| `border.subtle`, `border.strong`, `border.dashed` | 分隔线/输入边框/虚线 | |
| `accent.primary`, `accent.hover`, `accent.soft`, `accent.border` | 品牌强调色（按钮、选中、链接、末手/候选等由棋盘 token 另定） | 不用于胜负语义（胜利用 `board.win`） |
| `state.ok`, `okSoft`, `warning`, `warningSoft`, `warningBorder`, `warningText`, `danger`, `info`, `infoSoft` | 成功/警告/危险/信息状态 | 文字用 `warningText`（≥4.5），纯指示点/图标可用 `ok/danger/info`（≥3）；图标始终配文字 |
| `rowCurrent`, `selection` | 棋谱当前行、文本选区 | |

### 4.2 字体 `tokens.font`

- `families.display / ui / mono`：完整 CSS 字体栈字符串；回退必须写到通用族（`serif` / `sans-serif` / `monospace`）。
- `scale.{display,title,heading,body,small,micro,data,dataSmall}`：每个角色含 `sizePx`、`lineHeight`、`weight`（100–900）、`family`（`display|ui|mono`）、可选 `letterSpacing`。语义角色固定（状态大标题、对话框/品牌标题、分区标题、正文、辅助、eyebrow/字段标签、数字读数、坐标/角标），**皮肤只改值不改角色的用途与层次**。
- `numericVariant`：三套均为 `tabular-nums`（统计/手数/计时不跳动）。
- `data*` 与 `micro` 允许使用 `mono` 家族（C 的坐标/标签尤其依赖等宽）。

### 4.3 间距 `tokens.spacing`

`unit`、`scale[]`、`titlebarHeight`、`workspaceGap` / `workspaceGapCompact`、`sidebarWidth` / `sidebarWidthCompact`、`workspacePadding{top,right,bottom,left}`、`cardPaddingX/Y`、`sidebarGap`、`controlHeight{sm,md,lg}`。

- 允许在范围内变化以表达密度/气质：`sidebarWidth` **280–420px**（紧凑断点 `sidebarWidthCompact` 280–420，建议 ≤ 主值）、`workspaceGap` 8–40、`cardPadding` 0–24、`sidebarGap` 0–16。
- 结构不变：仍是"顶栏 + 棋盘列 + 侧栏"的三段骨架与同一顺序；断点与紧凑规则不因皮肤改变；B 的 `sidebarGap=0`、`cardPaddingX=0` 使用共享样式把卡片合并为整张面板，仅是组件外观差异，不改变组件顺序或功能。
- 触控/键盘命中区域不得缩小：按钮高度 ≥ 34–40px、棋盘交点命中半径由几何统一决定（见 §4.7）。

### 4.4 圆角 `tokens.radius`

`xs, sm, md, lg, xl, boardFrame, boardCanvas, pill`（px）。皮肤可改变气质（A 14–22、B 0–16、C 8–20），但同一组件语义使用同一角色（卡片 `lg`、对话框 `xl`、按钮 `md`、棋盘框 `boardFrame`、画布 `boardCanvas`、胶囊 `pill=999`）。

### 4.5 阴影 `tokens.shadow`

`flat / raised / overlay / board` 四个 CSS box-shadow 字符串。层级语义固定：卡片（raised）、模态（overlay）、棋盘框（board）。不得通过阴影堆叠改变遮挡/可点击区域；暗色皮肤以光晕替代投影时仍需保持边界可辨。

### 4.6 动效 `tokens.motion`

- `durationMs.{instant,fast,base,emphasis,thinkingPulse}`：三套默认 `80 / 160 / 220 / 420 / 1400`；皮肤可在范围内调整（`emphasis` 300–600，`thinkingPulse` 1000–1800，其余不得为 0 或超过 300）。`instant` 仅用于 hover/pressed 等反馈。
- `easing.{standard,decelerate}`：贝塞尔控制点数组（如 `[0.2,0.7,0.2,1]`）。
- `reducedMotion`：必须为 `"collapse"`。系统 `prefers-reduced-motion: reduce` 时：落子缩放/位移动画、胜线绘制、面板进入位移动画、无限循环小点全部折叠为即时状态变化；**状态文字、标记、焦点与颜色表达保持不变**。主题不得覆盖该降级。
- 禁止：棋盘呼吸/闪烁、每秒多次的候选更新闪烁、超过 3Hz 的闪烁；候选进度更新仍受协议事件节流（≤8Hz 补间）。

### 4.7 焦点环 `tokens.focus`

| 字段 | 说明 |
|---|---|
| `ringColor` | 焦点外环颜色；对 `surface.panel` 与 `bg.app.base` 均 ≥ 3:1 |
| `haloColor` | 内/外光晕色，保证焦点环在棋盘木底、深色底或按钮上也可见（双环） |
| `widthPx` | ≥ 2（键盘可见性） |
| `offsetPx` | ≥ 2（不与控件描边粘连） |
| `style` | `solid`（P3 固定；不得用虚线/低透明替代） |

焦点环仍通过全局 `:focus-visible` 显示，不得因皮肤移除。棋盘键盘光标使用同一对 `ringColor + haloColor` 的双环（实现见 v0.1 §5.8）。

### 4.8 背景 `tokens.background`

`pattern`（`paper-grain` | `dot-grid` | `blueprint-grid` | `none`）、`patternToken`（程序化生成器名，如 `inline-svg-noise` / `radial-dots` / `blueprint-lines`）、`opacity`（0–1）、`asset`（可选外部纹理路径，`null` 表示程序化）、`fallback`（无资源时退化为纯渐变）。三套 P3 皮肤均为程序化纹理 + `asset:null`；新增皮肤可用授权纹理资源，但缺失时必须回落到程序化渐变而不阻塞。

### 4.9 棋盘专属 `tokens.board`（CSS 与 Canvas 2D 共用）

| 分组 | 字段 | 语义 / Canvas 用法 |
|---|---|---|
| 布局 | `margin`（0.03–0.16） | 棋盘边距占画布比例；网格间距 = (尺寸 − 2×margin×尺寸)/（N−1）。**N 来自规则 geometry，不写死 15** |
| 材质/纹理 | `material`、`texture{type: wood|birch|slate, generator, seed, asset, fallback}` | 程序化木纹/桦木纹/石板噪点；`seed` 固定保证重绘不闪；`asset` 可替换为纹理图（缺失回退到渐变） |
| 木/石板 | `wood{base, highlight, shadow, lightAt[2], grainDark, grainLight, vignette}` | 径向渐变与木纹/暗角颜色；`lightAt` 为高光归一化坐标 |
| 棋盘框 | `frame{background, borderColor, inlayColor, paddingPx, radiusPx, canvasRadiusPx, shadow}` | 外框渐变/描边/内嵌金线/阴影；只改外观，不改变画布内边距与命中换算（命中基于实际画布几何） |
| 网格/星位/坐标 | `grid{color,width,outerBold}`、`stars{color,radius}`、`coordinates{color,font,weight,scale}` | 线宽/星位半径以格距为单位；坐标字号以格距比例；Canvas 文字只画坐标/序号 |
| 棋子 | `stones.radius`、`stones.black{highlight,mid,low,rim,edgeLight}`、`stones.white{highlight,mid,low,stroke}` | 径向渐变 + 轮廓/边缘光；`edgeLight` 是暗盘上黑子的必需可读性来源（见 §8）；`stroke` 是浅盘上白子的必需描边 |
| 阴影 | `shadow{color,blur,dy}` | 棋子投影（blur/dy 以格距为单位） |
| 最后一手 | `lastMove{color,ring,radius}` | 实心点 + 浅环；形状与候选/提示区分 |
| 候选 | `candidates{color,soft,fillStrong,text,softText}` | 候选环 + 排名数字；`visits` 条形由主色系 CSS 表达 |
| 提示 | `hint{color,halo}` | 金色/玉色/紫色提示环 + 光环（A 深玉、B 琥珀、C 紫），与末手/候选/胜利区分 |
| 胜利 | `win{color,glow,ring}` | 胜线 + 五子环（A 朱红、B 墨绿、C 黄铜金） |
| 禁手/非法 | `foul{color,halo}` | 叉号 + 原因横幅；文案来自规则层 |
| 手数 | `numbers{font,onBlack,onWhite}` | 复盘手数数字字体与黑白子上的字色 |

**不变量**：`N`（棋盘路数）、交点位置、命中映射、坐标记谱规则（A–O、1–15，A1 左上）由规则/几何决定，不由皮肤决定。`margin`/`stones.radius` 的变化由统一几何函数同时用于绘制与命中，因此不会出现"看着在 A 点、点到 B 点"的错位。

### 4.10 组件 token `tokens.components`（视觉外观，不改行为）

必填组件组：`titlebar, brandMark, brandWord, brandTag, nav, card, status, chip, button, result, input, dialog, moves, switch, tag`。所有字段只描述外观（背景/描边/圆角/阴影/文字色/指示条高度/字体角色等），共享组件样式消费它们；**皮肤不能通过这些 token 改变点击行为、状态或布局顺序**。

| 组件 | 关键字段（节选） | 说明 |
|---|---|---|
| `titlebar` | `background, borderBottom, backdropBlurPx` | 顶栏外观 |
| `brandMark/Word/Tag` | `brandMark.glyph`（可选，1.1.0）、`background,color,radiusPx,borderColor,fontSizePx,fontFamilyRole,letterSpacing, ...` | `brandMark.glyph` 为品牌标记字符：A=`五`、B/C=`5`，缺省回退 `五`；**仅品牌标记允许随主题变化**，其余文案/标题不随主题变化；仅文字图形，不承载状态 |
| `nav` | `itemColor,itemActiveColor,activeBackground,activeIndicatorColor,containerBackground,radiusPx,indicatorHeightPx` | 导航当前项表达不同（A 下划线胶囊 / B 白色凸起 / C 下划线发光），文案/顺序/交互不变 |
| `card` | `background,alternateBackground,borderColor,radiusPx,shadow,paddingX/Y` | 卡片可被皮肤表现为描边卡片或整张面板分隔（B） |
| `status` | `titleFontRole,titleSizePx,titleColor,subColor,badgeBackground,badgeColor,badgeBorder` | 状态卡外观 |
| `chip`, `tag` | `background,borderColor,color,radiusPx(,fontSize…)` | 胶囊/标签 |
| `button` | `radiusPx,heightPx,primary*/accent*/secondary*/ghostColor` | 四类按钮外观；**高度不得低于 34px** |
| `result` | `background,borderColor,sealBackground,sealColor,sealBorder,sealRadiusPx` | 终局结果卡/印章 |
| `input` | `background,borderColor,color,radiusPx,heightPx` | 输入与下拉 |
| `dialog` | `background,borderColor,radiusPx,overlayColor,shadow,settingsTabsBackground` | 设置弹窗 |
| `moves` | `currentBackground,currentBarColor,plyColor,coordColor,nextBorderColor` | 棋谱行 |
| `switch` | `trackBackground,checkedBackground,knobColor` | 开关 |

**品牌标记字符 `components.brandMark.glyph`（P3a F4，1.1.0 新增可选字段）**

- 值：1–4 个非空白字符的字符串（schema：`type: "string"`、`minLength: 1`、`pattern: "^\\S{1,4}$"`、`default: "五"`）；**内置值：A `a-ink` = `五`，B `b-studio` = `5`，C `c-instrument` = `5`**。三套内置主题都随包携带该字段；字段本身为**可选**，后续/第三方皮肤可以省略。
- 消费：客户端读取当前主题的该字段渲染品牌标记（装饰性图形，保持 `aria-hidden="true"`）；缺失、为空或非法时回退为 `五`；不得在页面模板写死某一皮肤的字符。CSS 变量映射：`components.brandMark.glyph` → `--five-comp-brand-mark-glyph`（由当前变量生成器自动产出）。
- 边界：**这是唯一允许随主题变化的文字字符**。`document.title`、状态/按钮/提示/错误/菜单/标题等文案一律不随主题变化；品牌标记仍不承载状态或可访问语义。缺省回退属于 v1 契约，客户端不得因缺少该字段拒绝皮肤。

### 4.11 资源 `assets`

- `textures[]`：可选授权纹理（棋盘/背景）；元素包含 `id/type/url/license/fallback`（P3 三套均为空，使用程序化纹理）。
- `fonts[]`：`role`（`display|ui|mono`）、`family`、`fallbacks[]`、`source`（`system|bundled|remote`，P3 只允许 `system`/`bundled`）、`files[]`、`weights[]`、`license`、`bundle{candidate,note}`。
- 三套 P3 皮肤当前均为 `source:"system"`、`files:[]`；A 的 `display`（Noto Serif SC，OFL-1.1）标注为 P3b 可内置候选（与 v0.2 O8 一致）。字体缺失/加载失败时按 `families` 的回退链降级，不阻塞。
- 远程资源在 P3 一律不加载（本地优先/安全边界；未来如支持需用户批准并更新契约）。

### 4.12 单一来源映射（示例）

| Theme JSON 路径 | CSS 自定义属性 | Canvas / 其它消费 |
|---|---|---|
| `tokens.color.accent.primary` | `--five-color-accent-primary` | — |
| `tokens.font.scale.display` | `--five-font-scale-display-size` 等 | — |
| `tokens.spacing.sidebarWidth` | `--five-space-sidebar-width` | 布局 |
| `tokens.radius.lg` | `--five-radius-lg` | — |
| `tokens.shadow.raised` | `--five-shadow-raised` | — |
| `tokens.motion.durationMs.fast` | `--five-motion-fast` | JS 动画读取同一值 |
| `tokens.focus.ringColor` / `haloColor` | `--five-focus-ring` / `--five-focus-halo` | 棋盘键盘光标 |
| `tokens.background.pattern` | `data-pattern` / `--five-bg-pattern` | 程序化纹理生成器 |
| `tokens.board.wood.*`, `board.grid.*`, `board.stones.*`, `board.lastMove.*`, `board.candidates.*`, `board.win.*`, `board.numbers.*` | `--five-board-*`（用于外框/静态说明） | **CanvasTheme**（`woodBase/woodHi/...`）由同一对象映射（映射函数见原型生成脚本） |
| `tokens.components.*` | `--five-comp-*` | 组件样式 |

> v0.3 评审原型 `mockups/skin-shell-v0.3.html` 用于验证"同一 DOM/交互下三套皮肤即时切换"：**Canvas 渲染配置由 `themes/*.theme.v1.json` 的 `board` 字段生成**（单一来源），CSS 暂用三套参考样式表按 `body[data-skin]` 作用域导入；A 的 `--muted` 已按 v0.3 token 修正为 `#746858`（见 §8）。P3 生产实现应按本契约从 theme JSON 生成 CSS 变量表，不复制原型 CSS。

---

## 5. 加载、切换、持久化与回退

1. **内置注册表**：`a-ink`（默认）、`b-studio`、`c-instrument`，随 `five/web` 构建产物发布；按 `theme_id` 解析；未知 ID → 默认。
2. **启动**：在 `index.html` 头部内联一段最小启动脚本（或等价的同步初始化）读取 `localStorage["five.theme_id"]` → 校验存在/有效 → 设置根属性 `data-theme`、`data-scheme`、`color-scheme` → 注入 CSS 变量 → 首帧前应用，避免先闪默认再切。P3 不要求"跟随系统自动切皮肤"（A/B 均为浅色、C 为深色；跟随系统切皮肤会替用户做风格选择，列为未来可选：按皮肤提供 light/dark 变体或提供显式"跟随系统→浅色 A / 深色 C"选项，需另行确认）。
3. **切换**：设置 → 通用与外观 → 皮肤（A/B/C 单选）→ 即时更新 CSS 变量 + CanvasTheme + 重绘；不重载页面、不取消请求、不改 `state_version`、不关面板；写 `five.theme_id`。演示/评审条里的快捷切换不属于正式入口要求。
4. **持久化**：`localStorage["five.theme_id"]`，值必须是 `theme_id`（不是显示名）；读写异常降级为本次会话生效；登出/清数据后回默认 A。
5. **回退**：
   - 未知/无效/已移除的 `theme_id` → 默认 `a-ink`。
   - theme JSON 缺必填 token 或 `contract`/`schema_version` 不匹配 → 拒绝该皮肤 → 默认 `a-ink`。
   - 可选资源缺失 → 字体回退链 / 无纹理（纯渐变）/ 忽略资源；不阻塞。
   - `prefers-reduced-motion` → 按 `motion.reducedMotion="collapse"` 降级，且用户设置中的"动效关"优先于皮肤动效参数。
   - 读写 `localStorage` 失败 → 不报错，不阻断。
6. **无障碍播报**：切换成功可在 `aria-live=polite` 区域播报"已切换皮肤：B 澄明 Studio"（可选，不影响对局状态播报）；不播报 CSS/技术细节。

---

## 6. 三套内置皮肤一览（`themes/*.theme.v1.json`）

> 当前三套包 `version` 均为 `1.1.0`：A 的棋盘 token 为 1.0.1 值；B/C 含 1.0.2 的组件文本补丁；1.1.0 三套新增 `components.brandMark.glyph`（§4.10）。

| 项 | A `a-ink`（默认） | B `b-studio` | C `c-instrument` |
|---|---|---|---|
| 名称 / 方案 | 墨韵 Kaya / `light` | 澄明 Studio / `light` | 玄夜 Instrument / `dark` |
| 强调色 | 朱砂 `#B23A2C` | 钴蓝 `#2F5BFF` | 青 `#6FD3E8`；胜利黄铜 `#F0B24A` |
| 棋盘材质 | `kaya-wood`（程序化木纹，暖木） | `birch-wood`（程序化桦木纹，浅木） | `ink-slate`（程序化石板噪点，墨蓝） |
| 棋子可读性关键 | 白子靠 `stroke` + 阴影（本体对比 1.81/1.30；stroke 合成对亮部 4.34） | 白子靠 `stroke` + 阴影（1.23/1.08；合成对亮部 4.38） | 黑子靠 `rim`+`edgeLight`（本体 1.27/1.07；合成对亮部 3.18/5.19） |
| 品牌标记 | `五`（`brandMark.glyph`；缺省回退同值） | `5`（`brandMark.glyph`；缺省回退 `五`） | `5`（`brandMark.glyph`；缺省回退 `五`） |
| 字体 | 标题衬线 Noto Serif SC；正文 Noto Sans SC；数字等宽 | 全无衬线 Noto Sans SC；等宽数字 | 无衬线 Noto Sans SC；等宽标签/坐标/数字 |
| 背景纹理 | `paper-grain`（内联 SVG 噪点） | `dot-grid`（径向点阵） | `blueprint-grid`（细格线） |
| 组件外观 | 描边纸卡、印章品牌、下划线导航 | 白色整张面板、胶囊导航、色块统计 | 玻璃暗卡、下划线发光导航、青色读数 |
| 纯换色？ | 否：需 CSS + Canvas 参数 + 字体（衬线） | 否：需 CSS + Canvas 参数（浅木/蓝标记/墨绿胜利） | 否：需 CSS + Canvas 参数（暗盘/轮廓光/黄铜胜利） |
| 额外资源需求 | 衬线标题字体（OFL，P3b 可内置子集；缺省回退宋体/思源） | 无外部资源（系统无衬线/等宽） | 无外部资源（系统无衬线/等宽） |
| 纹理资源 | 无（程序化）；可选外部纸纹（缺失回退渐变） | 无（程序化点阵） | 无（程序化格线/噪点） |

**结论**：三套都不是"只换 CSS 变量"——每套都必须带自己的 `tokens.board`（Canvas 参数）；A 另外有字体资源候选（衬线）；B/C 无外部资源依赖。`themes/README.md` 有文件与使用说明。

---

## 7. 版本与兼容

- **契约版本**：`contract="five.theme/v1"` + `schema_version=1`。同一主版本内只允许新增可选 token/字段；删除/改语义/改默认行为 → 主版本 `v2` 并保留迁移窗口。客户端读取时忽略未知字段/token。
- **皮肤版本**：`version`（SemVer）。仅视觉值调整升 patch/minor；如 `required tokens` 或 `fallbacks` 语义变化需升 minor 并配合客户端契约；`theme_id` 不复用。持久化的仅是 `theme_id`，因此皮肤升级后用户仍留在同一皮肤。
- **新增皮肤**（P4+ 预留，P3 不做导入/商店）：新增一个符合本契约的 theme JSON + 可选资源并登记到内置注册表/清单，不需要改组件/状态机/协议/规则；新皮肤必须通过 `validate-themes.mjs`（字段 + 对比度 + 黑/白子可读性检查）与 UI E2E 截图评审，并补进本契约文档。第三方/不可信主题只允许数据（token/本地资源），不得执行脚本；远程资源默认禁止。
- **弃用**：皮肤下线遵循"标注 deprecated → 至少一个次版本兼容期 → 提示用户并回退默认 → 移除"，与 B.4 弃用流程一致。

---

## 8. 无障碍与对比度契约（每个皮肤都必须满足）

**硬性阈值**：正文/关键说明文字与面板或应用底色对比 ≥ 4.5:1（WCAG AA 正常文本）；大号标题 ≥ 3:1；非文本 UI（焦点环、状态指示点/图标、按钮边界）≥ 3:1；焦点环需 2px + 2px 偏移并配 `haloColor`（双环）以在任意背景可见；不得仅靠颜色传达信息（末手=点+环、候选=环+序号、提示=环+光环、胜=环+线+结果文案、禁手=× + 原因文案）；`text.muted` 仅可用于非必要标签且所有皮肤均低于 4.5（A 2.70/B 2.61/C 3.32），不得承载必要信息；`prefers-reduced-motion` 必生效；触控/鼠标命中区域不因皮肤变小。

**校验结果（`node themes/validate-themes.mjs`，实际运行）**：3 套皮肤 × 12 项文本/焦点对比度 = 36 项全部 PASS，`SUMMARY themes=3 failures=0`。

| 皮肤 | 正文主色/面板 | 辅助文字/面板（应用底色） | 强调色/面板 | 强调色上文字 | 焦点环/面板（应用底色） | muted/面板（仅非必要） |
|---|---|---|---|---|---|---|
| A `a-ink` | 14.03 | 5.04（4.62） | 5.51 | 5.53 | 5.51（5.05） | 2.70（信息性） |
| B `b-studio` | 17.96 | 5.01（4.59） | 5.17 | 5.17 | 5.17（4.74） | 2.61（信息性） |
| C `c-instrument` | 15.24 | 5.72（6.19） | 10.14 | 9.76 | 10.14（10.96） | 3.32（信息性） |

> **v0.3 修正**：v0.1 中 A 的辅助文字 `#7A6E5E` 对应用底色只有 4.23:1（低于 4.5）；v0.3 token 已改为 `#746858`（面板 5.04 / 应用底色 4.62），原型同步；v0.1 历史截图保留原值。

**棋盘/标记可读性检查（token 1.0.1；`validate-themes.mjs` 的棋盘读数是建议值，P3a 硬性校验见 §8.1）**

| 皮肤 | 黑子本体/盘面亮部 | 白子本体/盘面亮部 | 边缘光/描边（合成后） | 末手·候选环·胜线/盘面基色 | 提示·禁手/盘面基色 | 结论/要求 |
|---|---|---|---|---|---|---|
| A | 10.20 | **1.30** | 白子 `stroke` 对木底亮部 4.34 | 2.60（代理）·3.28·3.07 | 3.02·4.09 | 白子本体对比低，**不得移除描边/阴影**；候选序号 4.89；胜线/胜环用双描边 + 形状/文案冗余 |
| B | 11.71 | **1.08** | 白子 `stroke` 对木底亮部 4.38 | 4.03（代理）·4.03·3.91 | 4.77·5.13 | 同上；候选序号 5.67；胜利绿线保留浅环和结果文案 |
| C | **1.07** | 11.88 | `rim` 3.18 / `edgeLight` 5.19（对亮部） | 9.43·10.26·9.43 | 8.82·7.49 | 暗盘上黑子本体对比低，**必须保留青/蓝边缘轮廓光与内外描边**；P3 实机（WebView2/不同亮度屏）需复测 |

- **末手标记不是木底图形**：它画在棋子之上，所以上表的 2.60/4.03 只是对木底的代理读数，不再作为判定口径。三套均为「色点 + 对比环」双色，按棋子底色择一通道 ≥3:1：A 白子 4.69 / 黑子 10.57；B 4.94 / 12.13；C 7.43 / 11.71。
- **C 暗盘专项**：黑色棋子本体 `#222D3A` 对盘面 `#101923→#223244` 仅 1.07–1.27:1，可读性来自 `stones.black.edgeLight`（v1.0.1 `rgba(140,220,245,0.72)`）+ `rim`（v1.0.1 `rgba(160,208,238,0.50)`，360° 整圆保底）；契约把 `edgeLight` 列为必须非空（校验脚本硬性检查）。任何后续调整必须重跑 §8.1 校验并在目标显示器人工复核；若可读性不足，优先加强边缘光/描边而不是把黑子整体提亮到失去黑白区分度。
- **A/B 浅盘专项**：白色棋子本体对浅木盘对比低（A 1.30–1.81、B 1.08–1.23），可读性来自加粗后的 `stroke` + 阴影；不得移除/弱化。棋盘框在 B 为浅色边框，需保持白子阴影可见。
- **棋盘坐标/网格**：A/B/C 网格对盘面基色约 2.84 / 3.20 / 2.23（装饰性；坐标在棋谱/UI 文本中重复承载），不单独作为信息载体；若未来提高无障碍等级（AAA/高对比模式）需另行提升并在契约中记录。
- **高对比/系统设置**：Windows 高对比度主题会覆盖 `forced-colors`；游戏棋盘 Canvas 不受强制色影响，需提供至少可辨的 DOM 镜像与文本（v0.2 §5.8 已规定）；P3b 做实测。

### 8.1 P3a 棋盘标记与棋子绘制规范（棋盘 token 1.0.1；B/C 组件补丁 1.0.2；当前包 1.1.0）

> 目的：把 §8「形状/文字冗余为硬性」落成可执行参数。token 值以 `themes/*.theme.v1.json` 为准（A 的棋盘值为 1.0.1；B/C 棋盘值同 1.0.1 并含 1.0.2 的组件文本补丁；三套当前包均为 `1.1.0`，1.1.0 只新增可选 `components.brandMark.glyph`，棋盘/组件数值同上）；函数级绘制约定、前后对比与检查脚本保存在 `_team/reports/five-p3-ux/`（`p3a-theme-remediation.v1.json`、`scripts/validate-remediation.mjs`）。

**（1）值级整改（仅 `tokens.board`，字段集/schema 不变，`version` 1.0.0 → 1.0.1）**

| 皮肤 | token | v1.0.0 → v1.0.1 | 目的 |
|---|---|---|---|
| A | `candidates.color` | `#B23A2C` → `#A53426` | 主候选环对木底 3.28 |
| A | `candidates.soft` | `rgba(150, 60, 44, 0.55)` → `#8A4A3A` | 非首位候选环对木底 3.28 |
| A | `candidates.text` | `#B23A2C` → `#7A2418` | 序号文本对木底 4.89 |
| A | `candidates.softText` | `rgba(150, 60, 44, 0.6)` → `#6B3527` | 非首位序号对木底 4.73 |
| A | `win.color` / `win.ring` | `#D9412B` / `#C63F2C` → `#B2301F` | 胜线/胜环核心对木底 3.07 |
| A | `stones.white.stroke` | `rgba(110, 92, 68, 0.42)` → `rgba(62, 46, 28, 0.72)` | 白子描边对亮部 4.34 |
| B | `candidates.soft` | `rgba(47, 91, 255, 0.45)` → `#5A73C8` | 非首位候选环对木底 3.47 |
| B | `candidates.text` | `#2F5BFF` → `#2546D2` | 序号文本对木底 5.67 |
| B | `candidates.softText` | `rgba(47, 91, 255, 0.65)` → `#3F57B8` | 非首位序号对木底 5.01 |
| B | `win.color` / `win.ring` | `#0E9F6E` → `#0A7F57` | 胜线/胜环核心对木底 3.91 |
| B | `stones.white.stroke` | `rgba(16, 24, 40, 0.16)` → `rgba(24, 34, 52, 0.62)` | 白子描边对亮部 4.38 |
| C | `stones.black.rim` | `rgba(150, 200, 235, 0.22)` → `rgba(160, 208, 238, 0.50)` | 全周内轮廓对亮部 3.18 |
| C | `stones.black.edgeLight` | `rgba(130, 210, 240, 0.55)` → `rgba(140, 220, 245, 0.72)` | 轮廓光对亮部 5.19 |
| C | `candidates.soft` | `rgba(111, 211, 232, 0.40)` → `rgba(111, 211, 232, 0.60)` | 非首位候选环对木底 4.47 |
| C | `candidates.softText` | `rgba(111, 211, 232, 0.62)` → `#7FC4D6` | 非首位序号对木底 9.09 |

保持不动：A `candidates.fillStrong`；B `candidates.color`（对木底 4.03，环不需改）；三套 `lastMove`、`hint`、`foul`、数字、网格、坐标、UI 语义色与组件 token。

**（2）绘制规则（CSS px；`cell` = 实际格距，由画布几何与规则 N 计算；以下为下限，不得再降）**

- **白子**：先按 `shadow` token 画阴影，再画棋子径向渐变（highlight → mid → low）；**必画** `white.stroke`，线宽 ≥ `max(1.5, 0.04×cell)`，半径 `r − 0.015×cell`，不得额外降低 alpha 或用更淡的描边替代。A/B 阴影不得关闭。
- **黑子**：`rim` 必画，360° 整圆，线宽 ≥ `max(1.25, 0.03×cell)`，半径 `r − 0.02×cell`；当 `edgeLight` 非空时必须叠加：沿 `0.05π → 0.95π` 的下/侧缘弧，线宽 ≥ `max(1.8, 0.06×cell)`，半径 `r − 0.025×cell`，线性渐变从透明到 `edgeLight`（对角线方向），不得加阴影或降低 globalAlpha。C 的 `rim` 保底、`edgeLight` 强化。
- **末手**：画在最后一颗棋子的最上层；色点半径 `lastMove.radius×cell`，颜色 `lastMove.color`；同心环半径 `lastMove.radius×cell + max(2.0, 0.06×cell)`，线宽 ≥ `max(1.5, 0.035×cell)`，颜色 `lastMove.ring`；**色点与环同时画**（禁止只在木底上画点）。
- **候选**：只在存在候选数据时绘于空交点。首位：填充 `candidates.fillStrong`，环 `candidates.color`，线宽 ≥ `max(1.8, 0.07×cell)`，序号 `candidates.text`；非首位：不填充，环 `candidates.soft`，线宽 ≥ `max(1.3, 0.045×cell)`，序号 `candidates.softText`。序号字号 ≥ `max(12, 0.34×cell)` px、字重 ≥600、`tabular-nums`；先环后字，字不得被裁切。序号是文本，故按 4.5:1 校验。
- **胜利**：`win.color`/`win.ring` 单独在木底或黑/白子上都可能不足 3:1，**必须双描边**：外衬线取 `tokens.color.surface.raised`（A `#FDFBF6` / B `#FFFFFF` 浅衬线，C `#1A2430` 深衬线），核心取胜色。
  - 胜线画在棋子之下（沿用 v0.3 原型顺序）：先 HALO，线宽 = 核心 + 2×`max(1.5, 0.04×cell)`；再核心 `win.color`，线宽 `0.085×cell`（≥2.5），round cap。`win.glow` 只能作额外柔光，不能替代 HALO。
  - 五子环（棋子上）：先 HALO，线宽 = 核心 + 2×`max(1.2, 0.03×cell)`；再核心 `win.ring`，线宽 ≥ `max(1.6, 0.055×cell)`；半径 `cell×(stones.radius + 0.06)`。
  - 两端点（棋子上）：先 HALO 圆，半径 = 点半径 + `max(1.25, 0.035×cell)`；再 `win.color` 圆，半径 `0.095×cell`。
  - 必须同时存在结果/aria-live 文案（含获胜方与 `winning_cells` 原因，来自协议）；Canvas 只承担图形冗余。
- **提示 / 禁手 / 焦点 / 手数**：维持既有形状与文本冗余（提示环 + halo + 文案；禁手 × + 原因文案；焦点 2px 双环；手数 `numbers.onBlack/onWhite` ≥4.5:1）。`prefers-reduced-motion` 下只折叠动效，标记、焦点与文案保持不变。

**（3）绘制上下文校验读数（`validate-remediation.mjs`，实际运行）**

| 检查（阈值） | A | B | C |
|---|---|---|---|
| 候选主环 / 木底、亮部（≥3） | 3.28 / 4.57 | 4.03 / 4.56 | 10.26 / 7.56 |
| 候选软环 / 木底、亮部（≥3） | 3.28 / 4.57 | 3.47 / 3.92 | 4.47 / 3.76 |
| 候选序号 text / softText 对木底（≥4.5） | 4.89 / 4.73 | 5.67 / 5.01 | 13.03 / 9.09 |
| 胜线核心 / 木底、亮部（≥3） | 3.07 / 4.28 | 3.91 / 4.43 | 9.43 / 6.95 |
| 胜线/胜环 黑子底通道（核心或 HALO，≥3） | 14.52 | 12.49 | 7.43 |
| 胜线/胜环 白子底通道（≥3） | 5.54 | 4.79 | 14.27 |
| 白子描边合成 / 木底亮部（≥3） | 4.34 | 4.38 | 不适用（白子本体 11.88） |
| 黑子 `rim` 合成 / 亮部（≥3） | 不适用（黑子本体 10.20） | 不适用（11.71） | 3.18 |
| 黑子 `edgeLight` 合成 / 亮部（≥3） | 不适用 | 不适用 | 5.19 |
| 末手 白子 / 黑子通道（≥3） | 4.69 / 10.57 | 4.94 / 12.13 | 11.71 / 7.43 |
| 提示 / 禁手 对木底（≥3） | 3.02 / 4.09 | 4.77 / 5.13 | 8.82 / 7.49 |

命令与结果：`node D:\Develop\github\_team\reports\five-p3-ux\scripts\validate-remediation.mjs` → `SUMMARY themes=3 token_overrides=19 before_failures=30 after_failures=0 component_overrides=4 component_before_failures=4 component_after_failures=0`；`node themes/validate-themes.mjs` → `SUMMARY themes=3 failures=0`（36 项文本/焦点全 PASS）。before 值由规范文件的 `from` 还原 v1.0.0 得到。

**（4）边界（不得写成已实测）**：以上为 token 与绘制参数层的 WCAG 2.x 对比度计算，不包含 Canvas 抗锯齿/阴影模糊、显示器亮度、DPR、Chrome 与 WebView2 实机差异。P3a **M0–M2 仅页面壳/棋盘壳**，标记与三皮肤完整渲染在 M3 落地；M3 必须按本规范截图目检并记录，之后才可声称实机可读性通过。不得通过调低 alpha、加 blur/滤镜、缩小线宽或删减形状/文案来"省事"。

**（5）组件文本色补丁（B/C `1.0.2`，已包含在当前 `1.1.0` 包内；来源：真实 M0–M2 页面走查）**：只改 `tokens.components` 的 4 个颜色值（字段集/schema 不变；当时 A 不动仍 `1.0.1`；三套现已统一为 `1.1.0`）。触发原因：页面实际使用了 B 的 `brandTag.color`（标题栏白色底）与 `.tag.color`、C 的 `brandTag.color` 与 `moves.plyColor`，而 `validate-themes.mjs` 的 12 对文本检查不覆盖组件 token；实测 B 品牌副标仅 3.75–3.78:1、标签 3.47:1，C 棋谱手数 `plyColor` 对面板仅 3.32:1。

| 皮肤 | token | v1.0.1 → v1.0.2 | 校验读数（最小 4.5:1） |
|---|---|---|---|
| B | `components.brandTag.color` | `#7A8494` → `#667080` | 对标题栏 3.75 → 4.97；对自身 token 背景 3.40 → 4.51 |
| B | `components.tag.color` | `#7A8494` → `#667080` | 对应用底 3.47 → 4.59 |
| C | `components.brandTag.color` | `#6B7C90` → `#7C8DA0` | 对标题栏 4.52 → 5.68（留出渐变余量） |
| C | `components.moves.plyColor` | `#5E6D80` → `#8595A8` | 对手数面板 3.32 → 5.72（M4 棋谱列表用） |

> 这 4 对文本的校验已加入 `validate-remediation.mjs`（`component_*` 计数）；其余未在页面出现的组件 token 仍按 §8 的"页面实际使用即核对"原则处理，后续页面新增用法时补进走查清单。`document.title` 随皮肤变化、B 的 `.btn:hover` 文字不可见属前端实现问题，不通过 token 修改掩盖，见走查报告。

---

## 9. 与 P3 的关系、范围与验收

- **P3a（建议立即启动）**：实现本契约的加载器、CSS 变量生成、CanvasTheme 映射、`a-ink`/`b-studio`/`c-instrument` 三套内置皮肤与设置入口/持久化/回退；其他 P3a 主链路（见 v0.3 §4）不变。三套皮肤必须在 P3a 就可切换（用户已提出皮肤化；完成契约后新增皮肤主要是数据工作）。
- **P3b**：按皮肤决定是否内置字体（A 的衬线子集，见 O8）；可访问性完整包在三种皮肤下分别验证；深色/高对比等增强。
- **P3 不做**：用户导入皮肤/主题商店/在线下载、按系统自动切皮肤（除非用户另行确认）、远程字体/纹理、每皮肤独立组件/布局变体；3D 材质渲染仍在 P3 后（但材质 token 语义可复用）。
- **主题验收（建议）**：
  1. 设置中切换 A/B/C 即时生效、无刷新、无状态变化；刷新/重开后保持上次皮肤；清空 localStorage → 默认 A；未知 ID/损坏皮肤 → 回退 A；localStorage 不可用 → 仅本次会话生效不报错。
  2. 切换前后 DOM 节点数/功能按钮数/焦点顺序/场景不变（可用脚本断言，如 v0.3 自检：331/331/331 节点、46 按钮、5 卡片一致）；对局/候选/提示/胜线在切换前后保持同一状态与位置。
  3. `node themes/validate-themes.mjs` 0 failures；`node _team/reports/five-p3-ux/scripts/validate-remediation.mjs` 的 `after_failures=0` 且 `component_after_failures=0`；三套皮肤在目标 Chrome 与 Windows/WebView2 下目检（尤其 C 的黑子 `rim`+边缘光、A/B 的白子描边、A 的胜线/候选），P3a M3 起留实机截图与读数记录。
  4. 键盘焦点环在三套皮肤下可见；reduced-motion 生效；读屏不因切肤改变语义或播报错乱。
  5. 主题偏好不进入协议抓包、不进入 `GameRecord`、不改变 `state_version`。
  6. 品牌标记：A/B/C 分别渲染 `五`/`5`/`5`（来自 `components.brandMark.glyph`）；缺少该字段的皮肤回退 `五`；切换皮肤时 `document.title` 与所有非品牌标记文案（状态、按钮、提示、错误、菜单、标题等）保持不变。仅 `brandMark.glyph` 以及皮肤选择器自身的名称/当前主题标签可随皮肤变化。

---

## 10. 变更清单（相对 v0.1 视觉稿）

- A/B/C 由"互斥的三选一方向"改为**同一框架下的三套 skin packages**；不再有"选 A 就不能有 B"。
- 新增三份规范 token JSON、主题 Schema、校验脚本与 v0.3 可切换原型；A 的 `--muted` 从 `#7A6E5E` 修正为 `#746858` 以满足 AA。
- 明确"布局不变"的边界：允许侧栏宽度/间距在 280–420 / 8–40 等范围内变化；组件可被皮肤表现为卡片或整张面板，但组件集合、顺序、显隐规则与交互不变。
- 明确三套都需要 Canvas 参数（不是纯换色）；A 额外有衬线字体资源候选；B/C 无外部资源；纹理均为程序化 + 可替换回退。
- 皮肤偏好只存本地 `five.theme_id`，不进入协议/记录；默认 `a-ink`，不自动按系统切换（列为未来可选项）。
- **P3a 落地修订（2026-12-27，token 1.0.0 → 1.0.1）**：只改 `tokens.board` 数值、不改字段与 schema。A/B 提高候选环/序号与胜线/胜环对比、加粗白子描边；C 提高黑子 `rim`/`edgeLight` 与候选软环/软序号；新增 §8.1 绘制规范（末手双色点+环、胜线/胜环用 `surface.raised` 外衬线双描边、最小线宽与双描边参数），并新增绘制上下文校验（v1.0.0 30 项不达标 → v1.0.1 0 项）。默认 A 与用户已确认的三皮肤/P3a 范围不变。
- **P3a 组件文本色补丁（2026-12-27，B/C 1.0.1 → 1.0.2；A 仍 1.0.1）**：只改 4 个组件颜色值、不改字段/棋盘 token。B `brandTag.color`/`tag.color` 改为 `#667080`；C `brandTag.color` 改为 `#7C8DA0`、`moves.plyColor` 改为 `#8595A8`。来源为真实 M0–M2 页面走查（`_team/reports/five-p3-ux/stage1-theme-mapping-and-m0m2-walkthrough.md`）；组件文本检查从 4 项不达标降为 0。
- **P3a F4 品牌标记字段（2026-12-27，三套统一升 1.1.0）**：按 Chief 拍板新增可选 `components.brandMark.glyph`（A=`五`、B/C=`5`，缺省回退 `五`；仅品牌标记允许随皮肤变化，其它文案与 `document.title` 不随皮肤变化）。schema 同步增加 `brandMark.glyph` 的类型/长度/默认说明；`validate-themes.mjs` 校验内置三套 glyph 值及缺省策略。该变更为加法兼容的 minor 版本（A 1.0.1、B/C 1.0.2 → 1.1.0）；不改棋盘/组件数值、协议或规则。

---

## 11. 验证与文件

| 命令 | 结果 |
|---|---|
| `node docs/design/themes/validate-themes.mjs` | `SUMMARY themes=3 failures=0`；3×12 项文本/焦点对比度全部 PASS；三套 `brandMark.glyph` = 五/5/5 且缺省策略（文档/schema 的 fallback）核对通过；其余为棋盘/标记建议读数（§8） |
| `node _team/reports/five-p3-ux/scripts/validate-remediation.mjs` | `SUMMARY themes=3 token_overrides=19 before_failures=30 after_failures=0 component_overrides=4 component_before_failures=4 component_after_failures=0`；绘制上下文规则见 §8.1（设计期 token/参数校验，非实机截图） |
| `node docs/design/mockups/_v03_src/check-skin-shell.mjs` | `SKIN_SHELL PASS failures=0`：三皮肤切换后 `data-skin`/CSS 变量 `--accent`、`--muted`/品牌字符/Canvas 像素/持久化/默认回退/设置皮肤选择器/场景与 DOM 结构不变/`runtimeErrors=0` |

文件：`themes/theme.v1.schema.json`、`themes/{a-ink,b-studio,c-instrument}.theme.v1.json`、`themes/validate-themes.mjs`、`themes/README.md`、`mockups/skin-shell-v0.3.html`（生成源 `mockups/_v03_src/`）、`screenshots/skin-v0.3-*.png`。参考实现（视觉）仍为 v0.1 的三份 HTML；v0.1 文件未改动，保留作历史与视觉对照。
