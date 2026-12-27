# P3a 本地网关使用的 five_server stdio 行为（保障说明）

P3a 本地网关路线：Node 网关仅监听 `127.0.0.1`，做 Origin 校验/随机 token/CSP/静态资源，每个 WS 对应一个 `five_server --transport stdio` sidecar，按行转发 JSON 信封。协议/schema（v1，revision 1.0.1）**未改**；本页记录 stdio 行为与 P3a 需要的 CLI 保障。

## 行为约定

- 启动：`five_server --transport stdio [--eof-grace-ms N]`；stdin/stdout 行分隔 NDJSON（一行一个协议信封）；stdout 每行 `fflush`，UTF-8；接受 LF 与 CRLF（服务端去掉行尾 `\r`）。
- 输入错误：畸形 JSON → 输出 `evt error`（`code="parse_error"`，无响应 id），连接继续可用；空行忽略；非法 `--eof-grace-ms`（非整数或 >600000）进程以 exit 2 退出并打印错误/usage，未知参数同样 exit 2。
- 输出：`resp` 与 `evt` 顺序遵循协议（`resp` → 事件；异步搜索事件由服务线程写入 stdout）；网关应使用按行读取并原样转成 WS 文本帧。
- **stdin EOF（sidecar 回收）**：
  - 默认 `--eof-grace-ms 5000`：等待活动搜索自然完成（最多 N ms），随后取消剩余搜索（静默 shutdown 路径）并退出 0；保持 P2 既有行为（`protocol.capture-server-session.mjs` 依赖）。
  - `--eof-grace-ms 0`：立即取消活动搜索并退出 0（取消延迟由引擎 rollout 检查决定，实测 < 100 ms 级），适合网关在 WS 关闭时立即回收 sidecar，避免 5 秒尾部等待。
  - 无活动搜索时 EOF 立即退出 0；stdout 管道关闭不会产生额外线程/子进程。
- 生命周期：进程不派生其它进程、不 detach 线程；stdin 关闭/退出后进程自行结束，网关无需依赖强杀即可回收（可在超过 grace 后兜底 kill）。
- WS 传输仍为 Windows-only、无 TLS/鉴权/Origin 校验（P2 范围）；P3a 推荐只走网关 + stdio，不直接暴露 `--transport ws`。

## 网关对接建议（不属于 C++ 实现）

1. 每个浏览器 WS 连接 spawn 一个 `five_server --transport stdio --eof-grace-ms 0`（或默认值，取决于是否希望排空）；`ws.on('message')` 的每条文本按一行（若网关/客户端未带换行，网关补 `\n`）写入子进程 stdin。
2. 子进程 stdout 用 readline 拆行后 `ws.send(line)`；stderr 记录但不含 token；WS close/error 时 `child.stdin.end()`，等待 exit（可设 2s 超时后 `kill()`）并清理监听；`child.on('exit')` 关闭对应 WS，不再复用 sidecar。
3. token 只在网关与浏览器之间传递（header/子协议/查询参数由前端定），**不进入 five_server 参数/环境/日志**；协议信封不携带 token。
4. 网关应限制单条 WS 消息大小/行长度、并在多个连接之间保持 sidecar 隔离（一 WS 一 sidecar、一个 sidecar 一个会话）。
5. `--eof-grace-ms` 是可选加法 CLI；不传时行为与 P2 完全一致，现有网关无需修改即可继续工作。

## 自动化 smoke

- 仓库脚本 `five/protocol/stdio-gateway-smoke.mjs`（CTest `p3.stdio_gateway`，需 Node；`five_server` 目标存在时在 P2 测试中注册）：直接 spawn 真实 `five_server --transport stdio`，覆盖：
  1. LF/CRLF 行、hello → new_game → make_move → state 事件、干净 EOF exit 0 且 <2s；
  2. 畸形 JSON → `evt error parse_error` 后仍可 hello；
  3. `--eof-grace-ms 0` + 活动慢搜索 → stdin EOF 后 <2s 取消并 exit 0；
  4. 默认 EOF 排空：短搜索在 EOF 后仍完成并输出 `search_finished(completed)` + `move_made(state_version=4)` 再退出 0。
- 实际运行（P2 预设，Windows，2026-12-27）：`p2-release` CTest **18/18 通过**（含 `p3.stdio_gateway`）；`five_server --help` 输出 `five_server [--transport stdio|ws] [--port N] [--eof-grace-ms N]`。
- 兼容性：未改协议/schema/fixtures；`p2.service_protocol`、`p2.service_concurrency`、`protocol.*` 全部回归通过。
