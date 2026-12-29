# mockup 生成源（可选工具，非生产前端）

三份可评审原型 `../direction-a-ink.html`、`../direction-b-studio.html`、`../direction-c-instrument.html` 是**单文件、无外部依赖的最终产物**，直接双击即可打开。本目录保存生成它们的源文件，便于后续迭代（v0.2 起）时统一维护，而不是手改三份上万行的 HTML。

- **不是生产前端代码**：只是设计评审稿；不接入协议/引擎，不链接规则/搜索库；所有棋局、候选、统计与模型名均为示意数据。
- **不引入依赖**：仅用 Node.js 内置模块（建议 Node 18+，ESM）。

## 文件

| 文件 | 作用 |
|---|---|
| `base.css` | 共用结构样式（布局、顶栏、侧栏、棋盘框、对话框、状态提示等） |
| `body.html` | 共用 DOM 结构（6 个场景共用一套标记，`data-if` 控制场景显隐；`{{BRAND_MARK}}` 由主题替换） |
| `shared.js` | 场景切换、棋谱/候选渲染、设置页签、Canvas 2D 棋盘绘制（木纹/棋子/标记/胜线等） |
| `theme-a.mjs` | 方向 A 墨韵 Kaya：主题 CSS 变量 + 画布渲染参数（白名单对象 `A`） |
| `theme-b.mjs` | 方向 B 澄明 Studio（对象 `B`） |
| `theme-c.mjs` | 方向 C 玄夜 Instrument（对象 `C`） |
| `build.mjs` | 读取以上文件，输出 `../direction-*.html`（自动扫描 `theme-[abc].mjs`） |
| `check-mockups.mjs` | 可选自检：用 Chrome/Edge headless + DevTools 协议点一遍 6 场景、页签、分段按钮、取消/复盘流程，并检查运行时报错（默认找本机 Chrome/Edge，可用环境变量 `CHROME_PATH` 指定） |

## 重新生成

```powershell
cd D:\Develop\github\Monte-Carlo\five\docs\design\mockups\_src
node build.mjs
# 输出：../direction-a-ink.html、../direction-b-studio.html、../direction-c-instrument.html
```

修改场景数据/示意棋局 → 编辑 `shared.js` 顶部常量；改视觉 → 编辑对应 `theme-*.mjs` 的 `css` 或 `render`；改共用布局 → 编辑 `base.css` / `body.html`。

## 自检（可选）

```powershell
cd D:\Develop\github\Monte-Carlo\five\docs\design\mockups\_src
node check-mockups.mjs
# 期望：三段 === direction-*.html，每段 runtimeErrors=0，最后 FAILED_FILES=0（退出码 0）
```

该脚本只验证原型自己的静态交互与 Canvas 实际绘制（中心像素非空），不代表生产行为或引擎真实输出。

## 评审用法

- 直接打开 `../direction-*.html`；底部场景条切换：轮到你 / AI 思考 / 终局 / 复盘 / 设置 / 回退提示；顶栏、结果卡、取消按钮、设置页签与分段按钮可点（仅为观感评审）。
- URL 参数：`?scene=turn|thinking|won|review|settings|fallback`；`?clean=1` 隐藏底部评审条（截图用）。
- 截图（Chrome/Edge headless，1440×900）：

```powershell
& 'C:\Program Files\Google\Chrome\Application\chrome.exe' --headless=new --disable-gpu `
  --hide-scrollbars --force-device-scale-factor=1 --window-size=1440,900 `
  "--screenshot=D:\Develop\github\Monte-Carlo\five\docs\design\screenshots\a-thinking.png" `
  "file:///D:/Develop/github/Monte-Carlo/five/docs/design/mockups/direction-a-ink.html?clean=1&scene=thinking"
```

- 重新生成后请重新截图并复核（截图不自动生成；`screenshots/` 为人工触发 headless 渲染的产物）。

## 已知限制（v0.1 原型）

- 只有少量交互用于评审观感（切场景/切页签/取消/结果按钮/分段按钮）；回放步进、落子对弈、真实搜索等均未实现，也不应被当作生产行为。
- 无真机 Tauri/WebView2、读屏、系统缩放 125%/150%、性能 profile 验证；这些属于 P3 实现验收。
- 字体使用系统已安装的 Noto Serif/Sans SC（本机）；缺失时回退宋体/微软雅黑。
- 说明文档与设计令牌见 `../../five-ui-direction-v0.1.md`、`../../tokens.recommended.v0.1.json`。
