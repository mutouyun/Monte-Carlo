# P4A A3：ONNX Runtime CPU 推理接入（InferenceBackend / OnnxNNEvaluator / ModelRegistry）

范围：A3 只提供真实模型加载、校验、CPU 推理与评估器/注册表基础设施，并保留经典 MCTS 回退与身份上报；**不实现 PUCT 引擎、不新增 high/master 难度、不改协议/schema 1.0.1、不改规则层**。ONNX Runtime SDK 与 T0 模型均放在仓库外（`_team/artifacts/five/`），不进入 five 提交；默认构建不引入 ORT 依赖，可选目标由 `FIVE_BUILD_ONNXRUNTIME=ON` 开启。

## 1. 组件与边界

- `include/five/search/inference_backend.hpp`：后端无关的 `InferenceBackend`（`infer(features[batch*900], batch, ctx)` → raw `policy_logits[batch*225]` + `value[batch]`）、能力/错误码。只消费已编码特征，不做规则/掩码/softmax。
- `include/five/search/onnx_evaluator.hpp` + `src/search/onnx_evaluator.cpp`（`five_search`，无 ORT 编译依赖）：
  - `OnnxNNEvaluator(shared_ptr<InferenceBackend>, identity)` 实现 `IEvaluator::evaluate_batch`；
  - 用 `core::encode_features_v1` 编码（`[4,15,15]`，不改编码器）；batch 内逐个校验请求（非空/非终局/合法着法来自调用方 RuleSet、不重复/不占已落子格、15×15）；
  - 输出：value 直接取模型（行棋方视角 tanh ∈[-1,1]），policy 仅在调用方给出的 `legal_moves` 上做数值稳定 softmax，非法/未给出着法严格为 0、合法和 1±1e-5；不推导规则/禁手/合法着法；
  - 能力：`evaluator_id="onnx-nn"`、`evaluator_version="1.0.0"`、`has_policy/has_value=true`、`thread_safe/deterministic=true`、`input_encoding_version=1`、`action_space_size=225`；错误映射 `cancelled/invalid_request/encoding_mismatch/backend_unavailable/out_of_memory/inference_failed`。
- `include/five/search/onnx_runtime_backend.hpp` + `src/search/onnx_runtime_backend.cpp`（可选 `five_onnx`）：
  - `OnnxRuntimeBackend::create(options)` 使用 **ONNX Runtime 1.32.0 CPU**（显式 `AppendExecutionProvider_CPU`，默认/记录 `CPUExecutionProvider`；无 CUDA 包）；
  - 不依赖 ONNX/protobuf 库的最小 ModelProto 头解析，读取真实文件的 `ir_version`/默认域 `opset_import`；校验可选 `expected_sha256/bytes/opset/ir_version`、仅一个 float 输入 `features[batch,4,15,15]`（batch 动态）、两个 float 输出 `policy_logits[batch,225]`、`value[batch]`（batch 动态）；opset≤23、IR≤10（T0：17/8）；
  - `infer` 逐次检查 batch/特征长度/取消标志，Run 后核对输出形状/元素数并复制；异常映射 `inference_failed/out_of_memory`；session 支持并发 `Run`（声明 `thread_safe=true`）。
- `include/five/service/onnx_model_loader.hpp` + `src/service/onnx_model_loader.cpp`（可选 `five_onnx`）：
  - `load_onnx_model_registration(manifest_path, options)` 读取 AI 模型 manifest（`model_id/model_version/format`、`compatibility`、`onnx`、`trace` 等），校验：manifest 完整性、`format=onnx`、`compatibility`（`freestyle-gomoku` v1/config_hash/encoding 1/action 225/D4 或 identity）、IO 元数据、`onnx.file` 仅为同目录文件名、文件存在/字节数/sha256、ONNX 实际 opset/IR 与 manifest 一致、ORT session IO 名称/类型/形状/动态 batch、backend 能力；
  - 返回的 `ModelRegistration` 带真实 `model_sha256`、rule/encoding 兼容字段、opset/IR、backend/version、外部路径，`evaluator_factory` 为共享同一已校验 ORT backend 的 `OnnxNNEvaluator`；
  - 失败码：`model_not_found / model_hash_mismatch / model_invalid / model_incompatible / backend_unavailable`；`load_or_activate_onnx_model` 失败时保留已有活动模型，仅有 id 且未注册时登记 `available=false, unavailable_reason=<code>` 占位。
- `include/five/service/model_registry.hpp` + `src/service/model_registry.cpp`：
  - `ModelRegistration` 追加兼容/溯源字段（rule_id/version/config_hash、action_space_size、backend_version、opset/ir_version、artifact_bytes/路径、manifest_path）；P2 内置 `uniform-v1` 与 `nn-preview` 保持原样；
  - `find()` 返回 `shared_ptr<const ModelRegistration>` 快照；`activate_model()` 在互斥下原子替换活动注册并把旧快照压入历史（最多 8 条），进行中的 evaluator 仍安全持有旧后端；`rollback_model()` LIFO 恢复；`history_depth()` 查询；
- `resolve_search(..., expected_rule)`（新增可选参数，缺省 null 保持旧调用兼容）：会话规则身份与模型 `rule_id/rule_version/config_hash/encoding/action_space` 不匹配 → `fallback_used=true, fallback_reason="model_incompatible"`，回退 `classic-mcts` 并清空 evaluator/model 身份；未注册/不可用/哈希不符等分别上报 `model_not_found`/模型自身的 `unavailable_reason`；classic 引擎请求模型仍按 P2 语义 `evaluator_not_used`。`GameService` 在 `new_game`/`request_ai`/`analyze` 等解析点传入会话 `RuleInfo` 兼容信息；搜索事件与 GameRecord 使用解决后的实际身份（回退时 model/evaluator 为 null）。

## 2. 运行时边界（A3 不改变默认行为）

- `five_server` 默认仍使用 `builtin_model_registry()`（`uniform-v1` 可用、`nn-preview` 占位不可用）与 `classic-mcts`；**不会自动加载 T0 模型**，也不改变 `hello.models`/协议字段。真实模型通过 `ServiceOptions` 注入的 `ModelRegistry`（+ 消费 evaluator 的引擎）使用（测试中为 `onnx-probe` 测试引擎，仅测试文件内注册，不是内置引擎）。
- PUCT/high/master 属于 P4 后续；A3 交付的是其可直接复用的 backend/evaluator/registry/fallback 与真实 ORT 数值/延迟证据。

## 3. 构建与外部依赖（不进入仓库）

ONNX Runtime C++ SDK 1.32.0（MIT）来自 NuGet 包 `microsoft.ml.onnxruntime` 1.32.0（184,391,411 B，sha256 `a9150bc2992cbbb6722070da9910e1ffa989a8bfc67bdd5bb8e745ca755641db`；GitHub release zip 直连连接重置后改用同版本官方 NuGet 包），提取到：

`_team/artifacts/five/tools/onnxruntime-win-x64-1.32.0/sdk/{include,lib,bin}` + LICENSE/ThirdPartyNotices

- `bin/onnxruntime.dll` 20,602,168 B sha256 `348c3d29d6995eee37e3451825eaddb7ea7400be3afda6ca2286b12bc775f042`；`onnxruntime_providers_shared.dll` 21,816 B；
- `lib/onnxruntime.lib` 2,124 B（导入库）；头文件来自包内 `build/native/include`；许可 MIT（包内 LICENSE/ThirdPartyNotices 已复制到 sdk/）。
- 模型：`_team/artifacts/five/models/five-freestyle-t0/v001/{manifest.json,model.onnx,...}`（`model.onnx` 696,192 B，sha256 `e38529a000c5c4301debd04fcff43a3b55cda5a83ec27c146cd69e3c94b75c8a`，opset 17 / IR 8，输入 `features [batch,4,15,15]`，输出 `policy_logits [batch,225]` + `value [batch]`）。
- 构建（环境变量指向外部 SDK/模型/可选 parity fixture）：

```powershell
$env:FIVE_ONNXRUNTIME_ROOT = 'D:/Develop/github/_team/artifacts/five/tools/onnxruntime-win-x64-1.32.0/sdk'
$env:FIVE_ONNXRUNTIME_MODEL_DIR = 'D:/Develop/github/_team/artifacts/five/models/five-freestyle-t0/v001'
$env:FIVE_A3_PARITY_FIXTURE = 'D:/Develop/github/_team/artifacts/five/a3/t0-v001-cpp-parity.json'
cd D:\Develop\github\Monte-Carlo\five
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\build.ps1 -Preset p4a-inference -Test
```

`p4a-inference` 预设：`FIVE_BUILD_P0_TOOLS=OFF`、`FIVE_BUILD_P1_CORE=ON`、`FIVE_BUILD_P2_SERVICE=ON`、`FIVE_BUILD_ONNXRUNTIME=ON`；构建后 `onnxruntime.dll` 自动复制到测试/bench 可执行文件旁；普通 `p0/p1/p2/p4a` 预设不启用 ORT、不依赖外部 SDK/模型。

## 4. 测试与验证

- `search.onnx_evaluator_contract`（`tests/onnx_evaluator_test.cpp`，无 ORT 依赖，所有 P1/P2/p4a 预设均运行）：fake backend 下的 batch/掩码+softmax/value/tag、合法/非法请求与取消、错误映射、并发 evaluate_batch、能力与身份。
- `onnx.inference_contract`（`tests/onnx_inference_test.cpp`，仅 `p4a-inference`）：真实 T0 加载/SHA/opset/IR/IO 校验、缺失/损坏/不兼容错误、原子切换/回滚、`resolve_search` 兼容/回退、`GameService`+`ProtocolConnection` 真实身份与 fallback 事件上报；编译入 parity fixture 时与 Python ORT 参考对比（50 个验证局面 batch 推理）。
- `five_onnx_bench`（工具，不注册 CTest）：`--model-dir <T0> --warmup 30 --runs 300 --threads 4,1` 测 raw backend batch1/8 P50/P95；结果归档 `_team/reports/five-p4a/cpp-results/a3-onnx-*.txt`。
- 数值参考 fixture：`_team/artifacts/five/a3/t0-v001-cpp-parity.json`（50 个 A2 validation 局面，moves 前缀 + Python ORT CPU raw logits/value；生成脚本 `_team/artifacts/five/a3/gen_t0_cpp_parity.py`）。

实测（本机 N150，Windows，MSVC 19.50，ORT 1.32.0 CPU）：

- C++ vs Python ORT（50 局面，一次 batch）：max |Δlogits| 0，max |Δvalue| 0，raw argmax mismatch 0；evaluator 先验（掩码+softmax）max |Δprior| 2.31e-10，argmax mismatch 0。
- 延迟（warmup 30、runs 300、nearest-rank）：4 线程 batch1 P50 0.5008 ms / P95 1.0446 ms；batch8 P50 2.6703 ms / P95 4.1947 ms（摊薄 0.3338/0.5243 ms）；1 线程 batch1 P50 1.2664 / P95 1.3945 ms；batch8 P50 9.38 / P95 9.93 ms（摊薄 1.1725/1.2407 ms）。
- CTest：`p4a-inference`（含 ONNX 测试）与 `p2-release`（19 项，无 ORT）全绿；`p4a-release`/`p1-release` 仍通过（onnx evaluator 纯测试随 P1 集运行）。

## 5. 已知限制

- A3 不包含 PUCT 引擎；`five_server` 默认不会加载外部模型（无 CLI 模型加载入口，避免未评审的协议/运行时行为变化）；真实模型使用路径通过注入注册表/引擎验证。
- ORT SDK 仅安装 Windows x64 包（NuGet 包另含 linux-x64 `.so`，但未在本机构建/测试 Linux C++）；WSL/Linux 复跑为可选后续项。
- 模型 manifest 的 `search`/训练字段不由 C++ 校验（由 AI/QA validator 负责）；C++ 只校验推理所需字段与文件哈希/opset/IR/IO/兼容性。
- `nn-preview` 在 P2 协议测试中仍要求 `available=false`、`model_not_found`；A3 不替换该内置占位，真实 T0 通过外部注册。
