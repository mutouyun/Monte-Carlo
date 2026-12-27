#include "five/service/onnx_model_loader.hpp"

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "core/json.hpp"
#include "five/core/sha256.hpp"
#include "five/search/onnx_evaluator.hpp"
#include "five/search/onnx_runtime_backend.hpp"

namespace five::service {
namespace {

using Json = five::core::detail::Json;

constexpr std::uint32_t kMaxSupportedOpset = 23;
constexpr std::uint32_t kMaxSupportedIrVersion = 10;

ModelLoadError load_error(const std::string& code, std::string message) {
    return ModelLoadError{code, std::move(message)};
}

bool get_string(const Json& obj, const char* key, std::string& out) {
    const Json* value = obj.find(key);
    if (value == nullptr || !value->is_string()) return false;
    out = value->as_string();
    return true;
}

bool get_u32(const Json& obj, const char* key, std::uint32_t& out) {
    const Json* value = obj.find(key);
    if (value == nullptr || !value->is_integer()) return false;
    std::uint64_t parsed = 0;
    if (value->is_signed_integer()) {
        const std::int64_t s = value->as_int64();
        if (s < 0) return false;
        parsed = static_cast<std::uint64_t>(s);
    } else {
        parsed = value->as_uint64();
    }
    if (parsed > 0xFFFFFFFFu) return false;
    out = static_cast<std::uint32_t>(parsed);
    return true;
}

bool get_u64(const Json& obj, const char* key, std::uint64_t& out) {
    const Json* value = obj.find(key);
    if (value == nullptr || !value->is_integer()) return false;
    if (value->is_signed_integer()) {
        const std::int64_t s = value->as_int64();
        if (s < 0) return false;
        out = static_cast<std::uint64_t>(s);
        return true;
    }
    out = value->as_uint64();
    return true;
}

const Json* get_object(const Json& obj, const char* key) {
    const Json* value = obj.find(key);
    return value != nullptr && value->is_object() ? value : nullptr;
}

bool is_lower_hex64(const std::string& text) {
    if (text.size() != 64) return false;
    for (const char c : text) {
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
    }
    return true;
}

bool read_text_file(const std::filesystem::path& path, std::string& out) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
    out.assign((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    return in.good() || in.eof();
}

bool valid_batch_dim(const Json& dim) {
    if (dim.is_string()) return dim.as_string() == "batch" || dim.as_string() == "N" || dim.as_string() == "B";
    if (dim.is_integer()) {
        if (dim.is_signed_integer()) return dim.as_int64() == -1;
        return false;
    }
    return false;
}

bool validate_manifest_io(const Json& onnx) {
    const Json* inputs = onnx.find("inputs");
    const Json* outputs = onnx.find("outputs");
    if (inputs == nullptr || !inputs->is_array() || inputs->as_array().size() != 1) return false;
    if (outputs == nullptr || !outputs->is_array() || outputs->as_array().size() != 2) return false;
    const Json& input = inputs->as_array()[0];
    if (!input.is_object()) return false;
    std::string name;
    std::string dtype;
    if (!get_string(input, "name", name) || name != "features" || !get_string(input, "dtype", dtype) || dtype != "FLOAT") {
        return false;
    }
    const Json* shape = input.find("shape");
    if (shape == nullptr || !shape->is_array() || shape->as_array().size() != 4) return false;
    const auto& in_shape = shape->as_array();
    if (!valid_batch_dim(in_shape[0])) return false;
    const std::uint32_t expected[3] = {4, 15, 15};
    for (std::size_t i = 0; i < 3; ++i) {
        if (!in_shape[i + 1].is_integer() || !in_shape[i + 1].is_unsigned_integer() ||
            in_shape[i + 1].as_uint64() != expected[i]) {
            return false;
        }
    }
    bool has_policy = false;
    bool has_value = false;
    for (const Json& output : outputs->as_array()) {
        if (!output.is_object()) return false;
        std::string output_name;
        std::string output_dtype;
        if (!get_string(output, "name", output_name) || !get_string(output, "dtype", output_dtype) ||
            output_dtype != "FLOAT") {
            return false;
        }
        const Json* output_shape = output.find("shape");
        if (output_shape == nullptr || !output_shape->is_array() || output_shape->as_array().empty()) return false;
        const auto& dims = output_shape->as_array();
        if (!valid_batch_dim(dims[0])) return false;
        if (output_name == "policy_logits") {
            if (dims.size() != 2 || !dims[1].is_integer() || !dims[1].is_unsigned_integer() ||
                dims[1].as_uint64() != 225) {
                return false;
            }
            has_policy = true;
        } else if (output_name == "value") {
            if (dims.size() != 1) return false;
            has_value = true;
        } else {
            return false;
        }
    }
    return has_policy && has_value;
}

struct MinimalIdentity {
    std::string model_id;
    std::string model_version;
    std::string display_name;
    std::string rule_id;
    std::uint32_t rule_version = 0;
    std::string rule_config_hash;
};

bool read_minimal_identity(const std::filesystem::path& manifest_path, MinimalIdentity& out) {
    std::string text;
    if (!read_text_file(manifest_path, text)) return false;
    Json manifest;
    std::string error;
    if (!Json::parse(text, manifest, error) || !manifest.is_object()) return false;
    if (!get_string(manifest, "model_id", out.model_id) || !get_string(manifest, "model_version", out.model_version)) {
        return false;
    }
    get_string(manifest, "display_name", out.display_name);
    const Json* compatibility = get_object(manifest, "compatibility");
    if (compatibility != nullptr) {
        get_string(*compatibility, "rule_id", out.rule_id);
        get_u32(*compatibility, "rule_version", out.rule_version);
        get_string(*compatibility, "config_hash", out.rule_config_hash);
    }
    return true;
}

}  // namespace

Result<ModelRegistration, ModelLoadError> load_onnx_model_registration(
    const std::string& manifest_path, const OnnxModelLoadOptions& options) {
    const std::filesystem::path manifest_file(manifest_path);
    std::error_code ec;
    if (manifest_path.empty() || !std::filesystem::is_regular_file(manifest_file, ec)) {
        return Result<ModelRegistration, ModelLoadError>::err(
            load_error("model_not_found", "model manifest not found: " + manifest_path));
    }
    std::string manifest_text;
    if (!read_text_file(manifest_file, manifest_text)) {
        return Result<ModelRegistration, ModelLoadError>::err(
            load_error("model_not_found", "cannot read model manifest: " + manifest_path));
    }
    Json manifest;
    std::string parse_error;
    if (!Json::parse(manifest_text, manifest, parse_error) || !manifest.is_object()) {
        return Result<ModelRegistration, ModelLoadError>::err(
            load_error("model_invalid", "invalid model manifest JSON: " + parse_error));
    }
    std::string model_id, model_version, display_name, format;
    if (!get_string(manifest, "model_id", model_id) || model_id.empty() ||
        !get_string(manifest, "model_version", model_version) || model_version.empty()) {
        return Result<ModelRegistration, ModelLoadError>::err(
            load_error("model_invalid", "manifest requires non-empty model_id and model_version"));
    }
    get_string(manifest, "display_name", display_name);
    if (display_name.empty()) display_name = model_id + "-" + model_version;
    if (!get_string(manifest, "format", format) || format != "onnx") {
        return Result<ModelRegistration, ModelLoadError>::err(
            load_error("model_incompatible", "manifest format must be onnx"));
    }
    const Json* onnx = get_object(manifest, "onnx");
    const Json* compatibility = get_object(manifest, "compatibility");
    if (onnx == nullptr || compatibility == nullptr) {
        return Result<ModelRegistration, ModelLoadError>::err(
            load_error("model_invalid", "manifest requires onnx and compatibility objects"));
    }

    std::string rule_id, config_hash, symmetry_group;
    std::uint32_t rule_version = 0, compat_encoding = 0, compat_action_space = 0;
    if (!get_string(*compatibility, "rule_id", rule_id) || rule_id.empty() ||
        !get_u32(*compatibility, "rule_version", rule_version) || rule_version == 0 ||
        !get_string(*compatibility, "config_hash", config_hash) || config_hash.empty() ||
        !get_u32(*compatibility, "input_encoding_version", compat_encoding) ||
        !get_u32(*compatibility, "action_space_size", compat_action_space) ||
        !get_string(*compatibility, "symmetry_group", symmetry_group) || symmetry_group.empty()) {
        return Result<ModelRegistration, ModelLoadError>::err(
            load_error("model_invalid", "manifest compatibility block is incomplete"));
    }
    if (compat_encoding != 1 || compat_action_space != 225 ||
        (symmetry_group != "D4" && symmetry_group != "identity")) {
        return Result<ModelRegistration, ModelLoadError>::err(
            load_error("model_incompatible", "model encoding/action-space/symmetry is not supported"));
    }

    std::string file, sha256;
    std::uint64_t bytes = 0;
    std::uint32_t opset = 0, ir_version = 0, onnx_encoding = 0;
    if (!get_string(*onnx, "file", file) || file.empty() ||
        !get_string(*onnx, "sha256", sha256) || !is_lower_hex64(sha256) ||
        !get_u64(*onnx, "bytes", bytes) || bytes == 0 ||
        !get_u32(*onnx, "opset", opset) || opset == 0 ||
        !get_u32(*onnx, "ir_version", ir_version) || ir_version == 0 ||
        !get_u32(*onnx, "input_encoding_version", onnx_encoding) || onnx_encoding != 1) {
        return Result<ModelRegistration, ModelLoadError>::err(
            load_error("model_invalid", "manifest onnx block is incomplete or invalid"));
    }
    if (!validate_manifest_io(*onnx)) {
        return Result<ModelRegistration, ModelLoadError>::err(
            load_error("model_incompatible", "manifest IO metadata does not match [batch,4,15,15] -> policy_logits/value"));
    }
    if (opset > kMaxSupportedOpset || ir_version > kMaxSupportedIrVersion) {
        return Result<ModelRegistration, ModelLoadError>::err(
            load_error("model_incompatible", "manifest opset/IR version is not supported"));
    }
    const std::filesystem::path relative_file(file);
    if (relative_file.is_absolute() || relative_file.has_parent_path() || file == "." || file == "..") {
        return Result<ModelRegistration, ModelLoadError>::err(
            load_error("model_invalid", "manifest onnx.file must be a plain file name next to the manifest"));
    }
    const std::filesystem::path model_path = manifest_file.parent_path() / relative_file;
    auto inspected = search::inspect_onnx_model_file(model_path.string());
    if (inspected.is_err()) {
        const search::InferenceError& e = inspected.error();
        std::string code = "model_invalid";
        if (e.code == search::inference_error_code::kModelNotFound) code = "model_not_found";
        else if (e.code == search::inference_error_code::kModelHashMismatch) code = "model_hash_mismatch";
        return Result<ModelRegistration, ModelLoadError>::err(load_error(code, e.message));
    }
    const search::OnnxModelFileInfo& file_info = inspected.value();
    if (file_info.bytes != bytes || file_info.sha256 != sha256) {
        return Result<ModelRegistration, ModelLoadError>::err(
            load_error("model_hash_mismatch", "model.onnx sha256/bytes does not match manifest"));
    }
    if (file_info.opset != opset || file_info.ir_version != ir_version) {
        return Result<ModelRegistration, ModelLoadError>::err(
            load_error("model_invalid", "model.onnx opset/ir_version does not match manifest"));
    }

    search::OnnxRuntimeBackendOptions backend_options;
    backend_options.model_path = model_path.string();
    backend_options.expected_sha256 = sha256;
    backend_options.expected_bytes = bytes;
    backend_options.expected_opset = opset;
    backend_options.expected_ir_version = ir_version;
    backend_options.input_name = "features";
    backend_options.policy_output_name = "policy_logits";
    backend_options.value_output_name = "value";
    backend_options.require_dynamic_batch = true;
    backend_options.intra_op_threads = options.intra_op_threads;
    backend_options.inter_op_threads = options.inter_op_threads;
    backend_options.enable_cpu_mem_arena = options.enable_cpu_mem_arena;
    backend_options.graph_optimization = options.graph_optimization;
    auto created = search::OnnxRuntimeBackend::create(backend_options);
    if (created.is_err()) {
        const search::InferenceError& e = created.error();
        std::string code = "backend_unavailable";
        if (e.code == search::inference_error_code::kModelNotFound) code = "model_not_found";
        else if (e.code == search::inference_error_code::kModelHashMismatch) code = "model_hash_mismatch";
        else if (e.code == search::inference_error_code::kModelInvalid) code = "model_invalid";
        else if (e.code == search::inference_error_code::kModelIncompatible) code = "model_incompatible";
        return Result<ModelRegistration, ModelLoadError>::err(load_error(code, e.message));
    }
    std::shared_ptr<search::InferenceBackend> backend(std::move(created.value()));
    const search::InferenceBackendCapabilities caps = backend->capabilities();
    if (caps.input_encoding_version != 1 || caps.action_space_size != 225 || caps.opset != opset ||
        caps.ir_version != ir_version) {
        return Result<ModelRegistration, ModelLoadError>::err(
            load_error("model_incompatible", "runtime capabilities do not match the manifest"));
    }

    search::OnnxNNEvaluatorIdentity identity;
    identity.evaluator_id = search::kOnnxNNEvaluatorId;
    identity.evaluator_version = search::kOnnxNNEvaluatorVersion;
    identity.model_id = model_id;
    identity.model_version = model_version;
    identity.model_sha256 = sha256;
    identity.format = "onnx";
    identity.backend_id = caps.backend_id;
    identity.backend_version = caps.backend_version;
    identity.opset = opset;
    identity.ir_version = ir_version;

    ModelRegistration registration;
    registration.model_id = model_id;
    registration.model_version = model_version;
    registration.display_name = display_name;
    registration.available = true;
    registration.evaluator_id = identity.evaluator_id;
    registration.evaluator_version = identity.evaluator_version;
    registration.input_encoding_version = 1;
    registration.model_sha256 = sha256;
    registration.format = "onnx";
    registration.backend_id = caps.backend_id;
    registration.backend_version = caps.backend_version;
    registration.rule_id = rule_id;
    registration.rule_version = rule_version;
    registration.rule_config_hash = config_hash;
    registration.action_space_size = 225;
    registration.opset = opset;
    registration.ir_version = ir_version;
    registration.artifact_bytes = bytes;
    registration.artifact_path = model_path.string();
    registration.manifest_path = manifest_file.string();
    registration.evaluator_factory = [backend, identity]() -> std::unique_ptr<search::IEvaluator> {
        return std::make_unique<search::OnnxNNEvaluator>(backend, identity);
    };
    return Result<ModelRegistration, ModelLoadError>::ok(std::move(registration));
}

bool load_or_activate_onnx_model(
    ModelRegistry& registry, const std::string& manifest_path, const OnnxModelLoadOptions& options,
    ModelLoadError* error) {
    auto loaded = load_onnx_model_registration(manifest_path, options);
    if (loaded.is_ok()) {
        std::string message;
        ModelRegistration registration = std::move(loaded.value());
        if (!registry.activate_model(std::move(registration), &message)) {
            if (error != nullptr) *error = load_error("model_invalid", message);
            return false;
        }
        return true;
    }
    if (error != nullptr) *error = loaded.error();
    MinimalIdentity identity;
    if (read_minimal_identity(std::filesystem::path(manifest_path), identity) &&
        !identity.model_id.empty() && !identity.model_version.empty() &&
        registry.find(identity.model_id) == nullptr) {
        ModelRegistration placeholder;
        placeholder.model_id = identity.model_id;
        placeholder.model_version = identity.model_version;
        placeholder.display_name = identity.display_name.empty()
                                       ? identity.model_id + "-" + identity.model_version
                                       : identity.display_name;
        placeholder.available = false;
        placeholder.unavailable_reason = loaded.error().code;
        placeholder.evaluator_id = search::kOnnxNNEvaluatorId;
        placeholder.evaluator_version = search::kOnnxNNEvaluatorVersion;
        placeholder.input_encoding_version = 1;
        placeholder.format = "onnx";
        placeholder.backend_id = "onnxruntime-cpu";
        placeholder.rule_id = identity.rule_id;
        placeholder.rule_version = identity.rule_version;
        placeholder.rule_config_hash = identity.rule_config_hash;
        placeholder.action_space_size = 225;
        placeholder.manifest_path = manifest_path;
        std::string message;
        registry.register_model(std::move(placeholder), &message);
    }
    return false;
}

}  // namespace five::service
