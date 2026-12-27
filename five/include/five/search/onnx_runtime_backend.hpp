#pragma once

#include <cstdint>
#include <memory>
#include <string>

#include "five/core/result.hpp"
#include "five/search/inference_backend.hpp"

namespace five::search {

struct OnnxRuntimeBackendOptions {
    std::string model_path;
    std::string expected_sha256;     // optional; lowercase hex, checked when non-empty
    std::uint64_t expected_bytes = 0;  // optional; 0 = skip size check
    std::uint32_t expected_opset = 0;   // optional; 0 = accept supported opset
    std::uint32_t expected_ir_version = 0;  // optional; 0 = skip
    std::string input_name = "features";
    std::string policy_output_name = "policy_logits";
    std::string value_output_name = "value";
    bool require_dynamic_batch = true;
    std::int32_t intra_op_threads = 0;  // 0 = ORT default
    std::int32_t inter_op_threads = 1;
    bool enable_cpu_mem_arena = true;
    std::string graph_optimization = "all";  // all | extended | basic | disabled
};

struct OnnxModelFileInfo {
    std::uint32_t ir_version = 0;
    std::uint32_t opset = 0;  // default ONNX domain ("ai.onnx" / empty domain)
    bool has_default_opset = false;
    std::uint64_t bytes = 0;
    std::string sha256;
};

// Parses the minimal ONNX ModelProto protobuf fields needed to verify the
// model contract (ir_version field 1, opset_import field 8) without depending
// on the ONNX/protobuf libraries, and computes the file SHA-256/byte size.
Result<OnnxModelFileInfo, InferenceError> inspect_onnx_model_file(const std::string& path);

// ONNX Runtime CPU backend (opset/IR validated against the file and optional
// expected values, strict IO contract: features [batch,4,15,15] -> raw
// policy_logits [batch,225] + value [batch]). The ORT session is owned via
// pimpl; this header has no ONNX Runtime include dependency.
class OnnxRuntimeBackend final : public InferenceBackend {
public:
    ~OnnxRuntimeBackend() override;
    OnnxRuntimeBackend(const OnnxRuntimeBackend&) = delete;
    OnnxRuntimeBackend& operator=(const OnnxRuntimeBackend&) = delete;

    static Result<std::unique_ptr<OnnxRuntimeBackend>, InferenceError> create(
        const OnnxRuntimeBackendOptions& options);

    InferenceBackendCapabilities capabilities() const override;
    Result<InferenceOutput, InferenceError> infer(
        Span<const float> features, std::uint32_t batch_size, JobContext& ctx) override;

private:
    struct Impl;
    explicit OnnxRuntimeBackend(std::unique_ptr<Impl> impl);
    std::unique_ptr<Impl> impl_;
};

}  // namespace five::search
