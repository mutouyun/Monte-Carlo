#include "five/search/onnx_runtime_backend.hpp"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <memory>
#include <new>
#include <string>
#include <utility>
#include <vector>

#include <onnxruntime_cxx_api.h>
#include <cpu_provider_factory.h>

#include "five/core/encoding.hpp"
#include "five/core/sha256.hpp"
#include "five/version.hpp"

namespace five::search {
namespace {

constexpr std::uint32_t kMaxSupportedOpset = 23;
constexpr std::uint32_t kMaxSupportedIrVersion = 10;

InferenceError inf_error(const char* code, std::string message, bool retryable = false) {
    return InferenceError{code, std::move(message), retryable};
}

bool read_varint(const std::vector<unsigned char>& data, std::size_t& pos, std::size_t end, std::uint64_t& out) {
    out = 0;
    unsigned shift = 0;
    while (pos < end && shift < 64) {
        const unsigned char byte = data[pos++];
        out |= static_cast<std::uint64_t>(byte & 0x7Fu) << shift;
        if ((byte & 0x80u) == 0) return true;
        shift += 7;
    }
    return false;
}

bool skip_field(const std::vector<unsigned char>& data, std::size_t& pos, std::size_t end, std::uint32_t wire) {
    switch (wire) {
        case 0: {
            std::uint64_t ignored = 0;
            return read_varint(data, pos, end, ignored);
        }
        case 1:
            if (end - pos < 8) return false;
            pos += 8;
            return true;
        case 2: {
            std::uint64_t length = 0;
            if (!read_varint(data, pos, end, length) || length > end - pos) return false;
            pos += static_cast<std::size_t>(length);
            return true;
        }
        case 5:
            if (end - pos < 4) return false;
            pos += 4;
            return true;
        default:
            return false;
    }
}

bool parse_opset_import(const std::vector<unsigned char>& data, std::size_t begin, std::size_t end,
                        std::string& domain, std::uint64_t& version) {
    std::size_t pos = begin;
    domain.clear();
    version = 0;
    while (pos < end) {
        std::uint64_t key = 0;
        if (!read_varint(data, pos, end, key)) return false;
        const std::uint32_t field = static_cast<std::uint32_t>(key >> 3);
        const std::uint32_t wire = static_cast<std::uint32_t>(key & 7u);
        if (field == 1 && wire == 2) {
            std::uint64_t length = 0;
            if (!read_varint(data, pos, end, length) || length > end - pos) return false;
            domain.assign(reinterpret_cast<const char*>(data.data() + pos), static_cast<std::size_t>(length));
            pos += static_cast<std::size_t>(length);
        } else if (field == 2 && wire == 0) {
            if (!read_varint(data, pos, end, version)) return false;
        } else if (!skip_field(data, pos, end, wire)) {
            return false;
        }
    }
    return true;
}

Ort::Env& ort_env() {
    static Ort::Env env(ORT_LOGGING_LEVEL_WARNING, "five-onnx");
    return env;
}

std::string lower_ascii(std::string s) {
    for (char& c : s) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return s;
}

}  // namespace

Result<OnnxModelFileInfo, InferenceError> inspect_onnx_model_file(const std::string& path) {
    std::error_code ec;
    if (!std::filesystem::is_regular_file(path, ec)) {
        return Result<OnnxModelFileInfo, InferenceError>::err(
            inf_error(inference_error_code::kModelNotFound, "model file not found: " + path));
    }
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return Result<OnnxModelFileInfo, InferenceError>::err(
            inf_error(inference_error_code::kModelNotFound, "cannot open model file: " + path));
    }
    std::string bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (!in.good() && !in.eof()) {
        return Result<OnnxModelFileInfo, InferenceError>::err(
            inf_error(inference_error_code::kModelInvalid, "cannot read model file: " + path));
    }
    OnnxModelFileInfo info;
    info.bytes = bytes.size();
    info.sha256 = core::sha256_hex(bytes);
    const std::vector<unsigned char> data(bytes.begin(), bytes.end());
    std::size_t pos = 0;
    while (pos < data.size()) {
        std::uint64_t key = 0;
        if (!read_varint(data, pos, data.size(), key)) {
            return Result<OnnxModelFileInfo, InferenceError>::err(
                inf_error(inference_error_code::kModelInvalid, "invalid ONNX protobuf varint key"));
        }
        const std::uint32_t field = static_cast<std::uint32_t>(key >> 3);
        const std::uint32_t wire = static_cast<std::uint32_t>(key & 7u);
        if (field == 1 && wire == 0) {
            std::uint64_t value = 0;
            if (!read_varint(data, pos, data.size(), value) || value > 0xFFFFFFFFu) {
                return Result<OnnxModelFileInfo, InferenceError>::err(
                    inf_error(inference_error_code::kModelInvalid, "invalid ONNX ir_version"));
            }
            info.ir_version = static_cast<std::uint32_t>(value);
        } else if (field == 8 && wire == 2) {
            std::uint64_t length = 0;
            if (!read_varint(data, pos, data.size(), length) || length > data.size() - pos) {
                return Result<OnnxModelFileInfo, InferenceError>::err(
                    inf_error(inference_error_code::kModelInvalid, "invalid ONNX opset_import"));
            }
            std::string domain;
            std::uint64_t version = 0;
            if (!parse_opset_import(data, pos, pos + static_cast<std::size_t>(length), domain, version)) {
                return Result<OnnxModelFileInfo, InferenceError>::err(
                    inf_error(inference_error_code::kModelInvalid, "invalid ONNX opset_import message"));
            }
            pos += static_cast<std::size_t>(length);
            if (domain.empty() || domain == "ai.onnx") {
                info.opset = static_cast<std::uint32_t>(version);
                info.has_default_opset = true;
            }
        } else if (!skip_field(data, pos, data.size(), wire)) {
            return Result<OnnxModelFileInfo, InferenceError>::err(
                inf_error(inference_error_code::kModelInvalid, "invalid ONNX protobuf field"));
        }
    }
    if (info.ir_version == 0 || !info.has_default_opset) {
        return Result<OnnxModelFileInfo, InferenceError>::err(
            inf_error(inference_error_code::kModelInvalid, "ONNX file is missing ir_version or default opset"));
    }
    return Result<OnnxModelFileInfo, InferenceError>::ok(std::move(info));
}

struct OnnxRuntimeBackend::Impl {
    InferenceBackendCapabilities caps;
    std::unique_ptr<Ort::Session> session;
    bool input_dynamic_batch = false;
    bool outputs_dynamic_batch = false;
    std::size_t input_elements_per_item = 0;
    std::size_t policy_elements_per_item = 0;
};

OnnxRuntimeBackend::OnnxRuntimeBackend(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}
OnnxRuntimeBackend::~OnnxRuntimeBackend() = default;

Result<std::unique_ptr<OnnxRuntimeBackend>, InferenceError> OnnxRuntimeBackend::create(
    const OnnxRuntimeBackendOptions& options) {
    try {
        if (options.model_path.empty()) {
            return Result<std::unique_ptr<OnnxRuntimeBackend>, InferenceError>::err(
                inf_error(inference_error_code::kInvalidRequest, "model_path is required"));
        }
        auto inspected = inspect_onnx_model_file(options.model_path);
        if (inspected.is_err()) {
            return Result<std::unique_ptr<OnnxRuntimeBackend>, InferenceError>::err(inspected.error());
        }
        const OnnxModelFileInfo& info = inspected.value();
        if (!options.expected_sha256.empty() && lower_ascii(options.expected_sha256) != info.sha256) {
            return Result<std::unique_ptr<OnnxRuntimeBackend>, InferenceError>::err(
                inf_error(inference_error_code::kModelHashMismatch, "model sha256 does not match expected"));
        }
        if (options.expected_bytes != 0 && options.expected_bytes != info.bytes) {
            return Result<std::unique_ptr<OnnxRuntimeBackend>, InferenceError>::err(
                inf_error(inference_error_code::kModelInvalid, "model byte size does not match expected"));
        }
        if (info.opset == 0 || info.opset > kMaxSupportedOpset || info.ir_version > kMaxSupportedIrVersion) {
            return Result<std::unique_ptr<OnnxRuntimeBackend>, InferenceError>::err(
                inf_error(inference_error_code::kModelIncompatible, "ONNX opset/IR version is not supported"));
        }
        if (options.expected_opset != 0 && info.opset != options.expected_opset) {
            return Result<std::unique_ptr<OnnxRuntimeBackend>, InferenceError>::err(
                inf_error(inference_error_code::kModelInvalid, "ONNX opset does not match manifest"));
        }
        if (options.expected_ir_version != 0 && info.ir_version != options.expected_ir_version) {
            return Result<std::unique_ptr<OnnxRuntimeBackend>, InferenceError>::err(
                inf_error(inference_error_code::kModelInvalid, "ONNX ir_version does not match manifest"));
        }

        Ort::SessionOptions session_options;
        if (options.intra_op_threads > 0) session_options.SetIntraOpNumThreads(options.intra_op_threads);
        if (options.inter_op_threads > 0) session_options.SetInterOpNumThreads(options.inter_op_threads);
        session_options.AppendExecutionProvider_CPU(options.enable_cpu_mem_arena ? 1 : 0);
        if (options.graph_optimization == "all") {
            session_options.SetGraphOptimizationLevel(GraphOptimizationLevel::ORT_ENABLE_ALL);
        } else if (options.graph_optimization == "extended") {
            session_options.SetGraphOptimizationLevel(GraphOptimizationLevel::ORT_ENABLE_EXTENDED);
        } else if (options.graph_optimization == "basic") {
            session_options.SetGraphOptimizationLevel(GraphOptimizationLevel::ORT_ENABLE_BASIC);
        } else if (options.graph_optimization == "disabled") {
            session_options.SetGraphOptimizationLevel(GraphOptimizationLevel::ORT_DISABLE_ALL);
        } else {
            return Result<std::unique_ptr<OnnxRuntimeBackend>, InferenceError>::err(
                inf_error(inference_error_code::kInvalidRequest, "unknown graph_optimization option"));
        }

        auto impl = std::make_unique<Impl>();
#ifdef _WIN32
        const std::wstring model_path = std::filesystem::path(options.model_path).wstring();
#else
        const std::string model_path = std::filesystem::path(options.model_path).string();
#endif
        impl->session = std::make_unique<Ort::Session>(ort_env(), model_path.c_str(), session_options);
        Ort::AllocatorWithDefaultOptions allocator;
        if (impl->session->GetInputCount() != 1) {
            return Result<std::unique_ptr<OnnxRuntimeBackend>, InferenceError>::err(
                inf_error(inference_error_code::kModelIncompatible, "model must have exactly one input"));
        }
        if (impl->session->GetOutputCount() != 2) {
            return Result<std::unique_ptr<OnnxRuntimeBackend>, InferenceError>::err(
                inf_error(inference_error_code::kModelIncompatible, "model must have exactly two outputs"));
        }
        {
            auto name = impl->session->GetInputNameAllocated(0, allocator);
            if (std::string(name.get()) != options.input_name) {
                return Result<std::unique_ptr<OnnxRuntimeBackend>, InferenceError>::err(
                    inf_error(inference_error_code::kModelIncompatible, "unexpected model input name"));
            }
            auto type_info = impl->session->GetInputTypeInfo(0);
            auto tensor_info = type_info.GetTensorTypeAndShapeInfo();
            if (tensor_info.GetElementType() != ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT) {
                return Result<std::unique_ptr<OnnxRuntimeBackend>, InferenceError>::err(
                    inf_error(inference_error_code::kModelIncompatible, "model input must be float32"));
            }
            const std::vector<std::int64_t> shape = tensor_info.GetShape();
            if (shape.size() != 4 || shape[1] != 4 || shape[2] != 15 || shape[3] != 15) {
                return Result<std::unique_ptr<OnnxRuntimeBackend>, InferenceError>::err(
                    inf_error(inference_error_code::kModelIncompatible, "model input must be [batch,4,15,15]"));
            }
            if (shape[0] > 0) {
                if (options.require_dynamic_batch) {
                    return Result<std::unique_ptr<OnnxRuntimeBackend>, InferenceError>::err(
                        inf_error(inference_error_code::kModelIncompatible, "model batch dimension must be dynamic"));
                }
                impl->input_dynamic_batch = false;
            } else {
                impl->input_dynamic_batch = true;
            }
            impl->input_elements_per_item = 4u * 15u * 15u;
        }
        std::string policy_name;
        std::string value_name;
        for (std::size_t i = 0; i < 2; ++i) {
            auto name = impl->session->GetOutputNameAllocated(i, allocator);
            const std::string output_name(name.get());
            auto type_info = impl->session->GetOutputTypeInfo(i);
            auto tensor_info = type_info.GetTensorTypeAndShapeInfo();
            if (tensor_info.GetElementType() != ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT) {
                return Result<std::unique_ptr<OnnxRuntimeBackend>, InferenceError>::err(
                    inf_error(inference_error_code::kModelIncompatible, "model outputs must be float32"));
            }
            const std::vector<std::int64_t> shape = tensor_info.GetShape();
            if (output_name == options.policy_output_name) {
                if (shape.size() != 2 || shape[1] != 225) {
                    return Result<std::unique_ptr<OnnxRuntimeBackend>, InferenceError>::err(
                        inf_error(inference_error_code::kModelIncompatible, "policy output must be [batch,225]"));
                }
                policy_name = output_name;
                impl->policy_elements_per_item = 225;
            } else if (output_name == options.value_output_name) {
                if (shape.size() != 1) {
                    return Result<std::unique_ptr<OnnxRuntimeBackend>, InferenceError>::err(
                        inf_error(inference_error_code::kModelIncompatible, "value output must be [batch]"));
                }
                value_name = output_name;
            } else {
                return Result<std::unique_ptr<OnnxRuntimeBackend>, InferenceError>::err(
                    inf_error(inference_error_code::kModelIncompatible, "unexpected model output name: " + output_name));
            }
            if (shape[0] > 0 && options.require_dynamic_batch) {
                return Result<std::unique_ptr<OnnxRuntimeBackend>, InferenceError>::err(
                    inf_error(inference_error_code::kModelIncompatible, "model output batch dimension must be dynamic"));
            }
        }
        if (policy_name.empty() || value_name.empty()) {
            return Result<std::unique_ptr<OnnxRuntimeBackend>, InferenceError>::err(
                inf_error(inference_error_code::kModelIncompatible, "model is missing policy/value outputs"));
        }
        impl->caps.backend_id = "onnxruntime-cpu";
        impl->caps.backend_version = Ort::GetVersionString();
        impl->caps.execution_provider = "CPUExecutionProvider";
        impl->caps.available_providers = Ort::GetAvailableProviders();
        if (std::find(impl->caps.available_providers.begin(), impl->caps.available_providers.end(),
                      "CPUExecutionProvider") == impl->caps.available_providers.end()) {
            return Result<std::unique_ptr<OnnxRuntimeBackend>, InferenceError>::err(
                inf_error(inference_error_code::kBackendUnavailable, "CPUExecutionProvider is not available"));
        }
        impl->caps.input_name = options.input_name;
        impl->caps.policy_output_name = policy_name;
        impl->caps.value_output_name = value_name;
        impl->caps.input_planes = 4;
        impl->caps.input_board_size = 15;
        impl->caps.input_encoding_version = kInputEncodingVersion;
        impl->caps.action_space_size = 225;
        impl->caps.opset = info.opset;
        impl->caps.ir_version = info.ir_version;
        impl->caps.supports_batch = true;
        impl->caps.max_batch_size = 0;
        impl->caps.thread_safe = true;
        impl->caps.deterministic = true;
        return Result<std::unique_ptr<OnnxRuntimeBackend>, InferenceError>::ok(
            std::unique_ptr<OnnxRuntimeBackend>(new OnnxRuntimeBackend(std::move(impl))));
    } catch (const Ort::Exception& e) {
        return Result<std::unique_ptr<OnnxRuntimeBackend>, InferenceError>::err(
            inf_error(inference_error_code::kModelInvalid, std::string("ONNX Runtime session failure: ") + e.what()));
    } catch (const std::bad_alloc&) {
        return Result<std::unique_ptr<OnnxRuntimeBackend>, InferenceError>::err(
            inf_error(inference_error_code::kOutOfMemory, "out of memory creating ONNX Runtime session"));
    } catch (const std::exception& e) {
        return Result<std::unique_ptr<OnnxRuntimeBackend>, InferenceError>::err(
            inf_error(inference_error_code::kBackendUnavailable, std::string("ONNX Runtime error: ") + e.what()));
    }
}

InferenceBackendCapabilities OnnxRuntimeBackend::capabilities() const { return impl_->caps; }

Result<InferenceOutput, InferenceError> OnnxRuntimeBackend::infer(
    Span<const float> features, std::uint32_t batch_size, JobContext& ctx) {
    if (batch_size == 0) {
        return Result<InferenceOutput, InferenceError>::err(
            inf_error(inference_error_code::kInvalidRequest, "batch_size must be >= 1"));
    }
    if (!impl_->input_dynamic_batch && batch_size > 1) {
        return Result<InferenceOutput, InferenceError>::err(
            inf_error(inference_error_code::kInvalidRequest, "model has a static batch dimension of 1"));
    }
    const std::size_t expected = static_cast<std::size_t>(batch_size) * impl_->input_elements_per_item;
    if (features.size() != expected) {
        return Result<InferenceOutput, InferenceError>::err(
            inf_error(inference_error_code::kInvalidRequest, "feature buffer size does not match batch_size"));
    }
    if (ctx.cancelled()) {
        return Result<InferenceOutput, InferenceError>::err(
            inf_error(inference_error_code::kCancelled, "job cancelled before inference"));
    }
    try {
        Ort::MemoryInfo memory_info = Ort::MemoryInfo::CreateCpu(OrtArenaAllocator, OrtMemTypeDefault);
        const std::int64_t input_shape[4] = {static_cast<std::int64_t>(batch_size), 4, 15, 15};
        Ort::Value input = Ort::Value::CreateTensor<float>(
            memory_info, const_cast<float*>(features.data()), expected, input_shape, 4);
        const char* input_names[] = {impl_->caps.input_name.c_str()};
        const char* output_names[] = {impl_->caps.policy_output_name.c_str(), impl_->caps.value_output_name.c_str()};
        std::vector<Ort::Value> outputs = impl_->session->Run(
            Ort::RunOptions{nullptr}, input_names, &input, 1, output_names, 2);
        if (outputs.size() != 2) {
            return Result<InferenceOutput, InferenceError>::err(
                inf_error(inference_error_code::kInferenceFailed, "ONNX Runtime returned unexpected output count"));
        }
        auto policy_info = outputs[0].GetTensorTypeAndShapeInfo();
        auto value_info = outputs[1].GetTensorTypeAndShapeInfo();
        const auto policy_shape = policy_info.GetShape();
        const auto value_shape = value_info.GetShape();
        if (policy_shape.size() != 2 || policy_shape[0] != batch_size || policy_shape[1] != 225 ||
            value_shape.size() != 1 || value_shape[0] != batch_size) {
            return Result<InferenceOutput, InferenceError>::err(
                inf_error(inference_error_code::kInferenceFailed, "ONNX Runtime returned unexpected output shape"));
        }
        const std::size_t policy_count = policy_info.GetElementCount();
        const std::size_t value_count = value_info.GetElementCount();
        if (policy_count != static_cast<std::size_t>(batch_size) * 225 || value_count != batch_size) {
            return Result<InferenceOutput, InferenceError>::err(
                inf_error(inference_error_code::kInferenceFailed, "ONNX Runtime returned unexpected element count"));
        }
        InferenceOutput out;
        out.batch_size = batch_size;
        out.policy_logits.resize(policy_count);
        out.value.resize(value_count);
        std::memcpy(out.policy_logits.data(), outputs[0].GetTensorData<float>(), policy_count * sizeof(float));
        std::memcpy(out.value.data(), outputs[1].GetTensorData<float>(), value_count * sizeof(float));
        if (ctx.cancelled()) {
            return Result<InferenceOutput, InferenceError>::err(
                inf_error(inference_error_code::kCancelled, "job cancelled after inference"));
        }
        return Result<InferenceOutput, InferenceError>::ok(std::move(out));
    } catch (const Ort::Exception& e) {
        return Result<InferenceOutput, InferenceError>::err(
            inf_error(inference_error_code::kInferenceFailed, std::string("ONNX Runtime inference failed: ") + e.what()));
    } catch (const std::bad_alloc&) {
        return Result<InferenceOutput, InferenceError>::err(
            inf_error(inference_error_code::kOutOfMemory, "out of memory during ONNX Runtime inference"));
    } catch (const std::exception& e) {
        return Result<InferenceOutput, InferenceError>::err(
            inf_error(inference_error_code::kInferenceFailed, std::string("inference failure: ") + e.what()));
    }
}

}  // namespace five::search
