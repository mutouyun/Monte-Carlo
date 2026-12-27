// P4A A3 ONNX Runtime C++ integration tests (only built with
// FIVE_BUILD_ONNXRUNTIME=ON): manifest/artifact validation, ORT CPU parity
// against the Python reference fixture, ModelRegistry atomic switch/rollback,
// resolve_search compatibility/fallback, and GameService event identity.
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "core/json.hpp"
#include "five/core/encoding.hpp"
#include "five/core/position.hpp"
#include "five/core/rule_config.hpp"
#include "five/core/rule_plugin.hpp"
#include "five/core/ruleset.hpp"
#include "five/search/classic_mcts.hpp"
#include "five/search/engine_registry.hpp"
#include "five/search/onnx_evaluator.hpp"
#include "five/search/onnx_runtime_backend.hpp"
#include "five/service/game_service.hpp"
#include "five/service/model_registry.hpp"
#include "five/service/onnx_model_loader.hpp"
#include "five/service/search_resolution.hpp"
#include "p2_test_client.hpp"

using namespace five;
using five::test::Json;
using five::test::JsonArray;
using five::test::JsonObject;

namespace {

constexpr const char* kModelDir = FIVE_A3_MODEL_DIR;
constexpr const char* kExpectedSha = "e38529a000c5c4301debd04fcff43a3b55cda5a83ec27c146cd69e3c94b75c8a";

std::shared_ptr<const core::RuleSet> make_ruleset() {
    auto result = core::RuleRegistry::builtin().create_ruleset("freestyle-gomoku", 1, core::RuleConfig{});
    if (result.is_err()) throw std::runtime_error("cannot create ruleset");
    return std::shared_ptr<const core::RuleSet>(std::move(result.value()));
}

std::string read_file(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) throw std::runtime_error("cannot read " + path.string());
    return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

void write_file(const std::filesystem::path& path, const std::string& text) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out) throw std::runtime_error("cannot write " + path.string());
    out.write(text.data(), static_cast<std::streamsize>(text.size()));
}

Json parse_file(const std::filesystem::path& path) {
    Json value;
    std::string error;
    if (!Json::parse(read_file(path), value, error)) throw std::runtime_error("JSON parse error: " + error);
    return value;
}

std::filesystem::path make_manifest_variant(const std::string& name, const std::function<void(Json&)>& mutate,
                                            bool copy_model = true) {
    const auto root = std::filesystem::temp_directory_path() / "five_a3_inference_test";
    const auto dir = root / name;
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    Json manifest = parse_file(std::filesystem::path(kModelDir) / "manifest.json");
    mutate(manifest);
    write_file(dir / "manifest.json", manifest.dump() + "\n");
    if (copy_model) {
        std::filesystem::copy_file(std::filesystem::path(kModelDir) / "model.onnx", dir / "model.onnx");
    }
    return dir;
}

service::ModelRegistration load_model() {
    service::OnnxModelLoadOptions options;
    options.intra_op_threads = 4;
    options.inter_op_threads = 1;
    auto loaded = service::load_onnx_model_registration(std::string(kModelDir) + "/manifest.json", options);
    if (loaded.is_err()) throw std::runtime_error("load model failed: " + loaded.error().code + ": " + loaded.error().message);
    return loaded.value();
}

void test_manifest_loader_and_validation() {
    service::ModelRegistration reg = load_model();
    FIVE_CHECK(reg.model_id == "five-freestyle-t0" && reg.model_version == "v001");
    FIVE_CHECK(reg.available && reg.format == "onnx" && reg.backend_id == "onnxruntime-cpu");
    FIVE_CHECK(reg.model_sha256 == kExpectedSha);
    FIVE_CHECK(reg.rule_id == "freestyle-gomoku" && reg.rule_version == 1);
    FIVE_CHECK(reg.rule_config_hash ==
               "sha256-cjson-v1:cea0901168d5b27f10f501bb4391df663dd27224f473978bea52eb4d632d110e");
    FIVE_CHECK(reg.input_encoding_version == 1 && reg.action_space_size == 225);
    FIVE_CHECK(reg.opset == 17 && reg.ir_version == 8);
    FIVE_CHECK(reg.evaluator_id == "onnx-nn" && reg.evaluator_version == "1.0.0" && reg.evaluator_factory);
    FIVE_CHECK(reg.artifact_bytes == 696192 && reg.artifact_path.find("model.onnx") != std::string::npos);
    FIVE_CHECK(!reg.backend_version.empty());
    {
        std::unique_ptr<search::IEvaluator> evaluator = reg.evaluator_factory();
        FIVE_CHECK(evaluator != nullptr);
        const auto caps = evaluator->capabilities();
        FIVE_CHECK(caps.evaluator_id == "onnx-nn" && caps.has_policy && caps.has_value);
        FIVE_CHECK(caps.input_encoding_version == 1 && caps.action_space_size == 225);
    }
    {
        auto backend = std::unique_ptr<search::IEvaluator>(reg.evaluator_factory());
        auto* onnx = dynamic_cast<search::OnnxNNEvaluator*>(backend.get());
        FIVE_CHECK(onnx != nullptr);
        if (onnx != nullptr) {
            const auto info = search::inspect_onnx_model_file(std::string(kModelDir) + "/model.onnx");
            FIVE_CHECK(info.is_ok() && info.value().sha256 == kExpectedSha);
            FIVE_CHECK(info.is_ok() && info.value().opset == 17 && info.value().ir_version == 8);
            const auto caps = onnx->backend()->capabilities();
            FIVE_CHECK(caps.backend_id == "onnxruntime-cpu" && caps.execution_provider == "CPUExecutionProvider");
        }
    }

    // Missing manifest.
    {
        auto r = service::load_onnx_model_registration(std::string(kModelDir) + "/does-not-exist.json");
        FIVE_CHECK(r.is_err() && r.error().code == "model_not_found");
    }
    // Corrupt model bytes -> SHA mismatch.
    {
        auto dir = std::filesystem::temp_directory_path() / "five_a3_inference_test" / "tampered_model";
        std::filesystem::remove_all(dir);
        std::filesystem::create_directories(dir);
        std::filesystem::copy_file(std::filesystem::path(kModelDir) / "manifest.json", dir / "manifest.json");
        std::string model = read_file(std::filesystem::path(kModelDir) / "model.onnx");
        model[100] = static_cast<char>(model[100] ^ 0x5A);
        write_file(dir / "model.onnx", model);
        auto r = service::load_onnx_model_registration((dir / "manifest.json").string());
        FIVE_CHECK(r.is_err() && r.error().code == "model_hash_mismatch");
    }
    // Missing model file (manifest present).
    {
        auto dir = make_manifest_variant("missing_model", [](Json&) {}, false);
        auto r = service::load_onnx_model_registration((dir / "manifest.json").string());
        FIVE_CHECK(r.is_err() && r.error().code == "model_not_found");
    }
    // Unsupported opset declared in manifest -> model_incompatible.
    {
        auto dir = make_manifest_variant("bad_opset", [](Json& manifest) {
            manifest.as_object()["onnx"].as_object()["opset"] = Json(99);
        });
        auto r = service::load_onnx_model_registration((dir / "manifest.json").string());
        FIVE_CHECK(r.is_err() && r.error().code == "model_incompatible");
    }
    // IO shape mismatch in manifest -> model_incompatible.
    {
        auto dir = make_manifest_variant("bad_io", [](Json& manifest) {
            auto& outputs = manifest.as_object()["onnx"].as_object()["outputs"].as_array();
            for (Json& out : outputs) {
                if (out.is_object() && out.as_object()["name"].is_string() &&
                    out.as_object()["name"].as_string() == "policy_logits") {
                    out.as_object()["shape"].as_array()[1] = Json(224);
                }
            }
        });
        auto r = service::load_onnx_model_registration((dir / "manifest.json").string());
        FIVE_CHECK(r.is_err() && r.error().code == "model_incompatible");
    }
    // Invalid manifest JSON -> model_invalid.
    {
        auto dir = std::filesystem::temp_directory_path() / "five_a3_inference_test" / "bad_json";
        std::filesystem::remove_all(dir);
        std::filesystem::create_directories(dir);
        write_file(dir / "manifest.json", "{not json");
        auto r = service::load_onnx_model_registration((dir / "manifest.json").string());
        FIVE_CHECK(r.is_err() && r.error().code == "model_invalid");
    }
    // Incompatible rule is carried in the registration (resolve_search rejects later).
    {
        auto dir = make_manifest_variant("renju_rule", [](Json& manifest) {
            manifest.as_object()["compatibility"].as_object()["rule_id"] = Json("renju");
        });
        auto r = service::load_onnx_model_registration((dir / "manifest.json").string());
        FIVE_CHECK(r.is_ok() && r.value().rule_id == "renju");
    }
    // load_or_activate registers an unavailable placeholder on failure and
    // never overwrites an existing active entry.
    {
        auto bad_dir = make_manifest_variant("activate_bad", [](Json& manifest) {
            manifest.as_object()["onnx"].as_object()["sha256"] =
                Json(std::string("0000000000000000000000000000000000000000000000000000000000000000"));
        });
        service::ModelRegistry registry;
        service::ModelLoadError error;
        FIVE_CHECK(!service::load_or_activate_onnx_model(registry, (bad_dir / "manifest.json").string(), {}, &error));
        FIVE_CHECK(error.code == "model_hash_mismatch");
        auto placeholder = registry.find("five-freestyle-t0");
        FIVE_CHECK(placeholder != nullptr && !placeholder->available &&
                   placeholder->unavailable_reason == "model_hash_mismatch");
        // Existing active entry must survive a failed reload.
        service::ModelRegistry active;
        FIVE_CHECK(service::load_or_activate_onnx_model(
            active, std::string(kModelDir) + "/manifest.json", {}, nullptr));
        FIVE_CHECK(active.find("five-freestyle-t0") != nullptr && active.find("five-freestyle-t0")->available);
        FIVE_CHECK(!service::load_or_activate_onnx_model(active, (bad_dir / "manifest.json").string(), {}, &error));
        FIVE_CHECK(active.find("five-freestyle-t0") != nullptr && active.find("five-freestyle-t0")->available &&
                   active.find("five-freestyle-t0")->model_sha256 == kExpectedSha);
    }
}

#ifdef FIVE_A3_PARITY_FIXTURE
void test_ort_parity_against_python_fixture() {
    auto rules = make_ruleset();
    Json fixture = parse_file(FIVE_A3_PARITY_FIXTURE);
    FIVE_CHECK(fixture.is_object());
    const Json* positions_json = fixture.find("positions");
    FIVE_CHECK(positions_json != nullptr && positions_json->is_array() && !positions_json->as_array().empty());
    if (positions_json == nullptr || !positions_json->is_array()) return;
    const auto& entries = positions_json->as_array();
    FIVE_CHECK(fixture.find("model_sha256") != nullptr &&
               fixture.find("model_sha256")->as_string() == kExpectedSha);
    service::ModelRegistration reg = load_model();
    auto evaluator_base = std::unique_ptr<search::IEvaluator>(reg.evaluator_factory());
    auto* evaluator = dynamic_cast<search::OnnxNNEvaluator*>(evaluator_base.get());
    FIVE_CHECK(evaluator != nullptr);
    if (evaluator == nullptr) return;

    std::vector<core::Position> positions;
    positions.reserve(entries.size());
    for (const Json& entry : entries) {
        const Json* moves = entry.find("moves");
        FIVE_CHECK(moves != nullptr && moves->is_array());
        core::Position position = rules->initial_position();
        for (const Json& mv : moves->as_array()) {
            FIVE_CHECK(mv.is_integer() && mv.is_unsigned_integer());
            auto applied = rules->apply(position, core::Move(static_cast<std::uint32_t>(mv.as_uint64())));
            FIVE_CHECK(applied.is_ok());
            if (applied.is_ok()) position = applied.value();
        }
        positions.push_back(position);
    }
    std::vector<std::vector<core::Move>> legal_lists;
    legal_lists.reserve(positions.size());
    std::vector<search::EvalRequest> requests;
    requests.reserve(positions.size());
    std::vector<float> features;
    features.reserve(positions.size() * core::kEncodingV1FeatureCount);
    for (std::size_t i = 0; i < positions.size(); ++i) {
        auto legal = rules->legal_moves(positions[i]);
        FIVE_CHECK(legal.is_ok() && !legal.value().empty());
        legal_lists.push_back(legal.is_ok() ? legal.value() : std::vector<core::Move>{});
        search::EvalRequest req;
        req.position = &positions[i];
        req.rules = rules.get();
        req.request_tag = static_cast<std::uint32_t>(i);
        requests.push_back(req);
        auto encoded = core::encode_features_v1(positions[i]);
        FIVE_CHECK(encoded.is_ok());
        features.insert(features.end(), encoded.value().begin(), encoded.value().end());
    }
    for (std::size_t i = 0; i < requests.size(); ++i) {
        requests[i].legal_moves = Span<const core::Move>(legal_lists[i].data(), legal_lists[i].size());
    }
    search::NullJobContext ctx;
    // 1) Raw backend logits/value vs Python ORT reference (all 50 positions in one batch).
    auto raw = evaluator->backend()->infer(Span<const float>(features.data(), features.size()),
                                           static_cast<std::uint32_t>(positions.size()), ctx);
    FIVE_CHECK(raw.is_ok());
    double max_logit_diff = 0.0;
    double max_value_diff = 0.0;
    int argmax_mismatch = 0;
    if (raw.is_ok()) {
        FIVE_CHECK(raw.value().batch_size == positions.size());
        for (std::size_t i = 0; i < entries.size(); ++i) {
            const Json& ref_logits = *entries[i].find("logits");
            FIVE_CHECK(ref_logits.is_array() && ref_logits.as_array().size() == 225);
            int ref_argmax = -1;
            double ref_best = -1e300;
            int cpp_argmax = -1;
            double cpp_best = -1e300;
            for (std::uint32_t a = 0; a < 225; ++a) {
                const double ref = ref_logits.as_array()[a].as_double();
                const double cpp = static_cast<double>(raw.value().policy_logits[i * 225 + a]);
                max_logit_diff = std::max(max_logit_diff, std::fabs(ref - cpp));
                if (ref > ref_best) { ref_best = ref; ref_argmax = static_cast<int>(a); }
                if (cpp > cpp_best) { cpp_best = cpp; cpp_argmax = static_cast<int>(a); }
            }
            if (ref_argmax != cpp_argmax) ++argmax_mismatch;
            const double ref_value = entries[i].find("value")->as_double();
            max_value_diff = std::max(max_value_diff, std::fabs(ref_value - static_cast<double>(raw.value().value[i])));
        }
        FIVE_CHECK(max_logit_diff <= 1e-4);
        FIVE_CHECK(max_value_diff <= 1e-4);
        FIVE_CHECK(argmax_mismatch == 0);
    }
    // 2) Evaluator batch API: value + masked softmax priors vs reference logits.
    auto eval = evaluator->evaluate_batch(Span<const search::EvalRequest>(requests.data(), requests.size()), ctx);
    FIVE_CHECK(eval.is_ok());
    double max_prior_diff = 0.0;
    int eval_argmax_mismatch = 0;
    if (eval.is_ok()) {
        FIVE_CHECK(eval.value().items.size() == entries.size());
        for (std::size_t i = 0; i < entries.size(); ++i) {
            const search::EvalItem& item = eval.value().items[i];
            FIVE_CHECK(item.request_tag == i);
            const double ref_value = entries[i].find("value")->as_double();
            FIVE_CHECK(std::fabs(ref_value - static_cast<double>(item.value)) <= 1e-4);
            const auto& ref_logits = entries[i].find("logits")->as_array();
            FIVE_CHECK(item.priors.size() == 225);
            double max_logit = -1e300;
            for (const core::Move& mv : legal_lists[i]) max_logit = std::max(max_logit, ref_logits[mv.index].as_double());
            double sum = 0.0;
            std::vector<double> w(225, 0.0);
            for (const core::Move& mv : legal_lists[i]) {
                w[mv.index] = std::exp(ref_logits[mv.index].as_double() - max_logit);
                sum += w[mv.index];
            }
            int ref_argmax = -1;
            double ref_best = -1e300;
            int cpp_argmax = -1;
            double cpp_best = -1e300;
            double prior_sum = 0.0;
            for (std::uint32_t a = 0; a < 225; ++a) {
                const bool legal = std::find_if(legal_lists[i].begin(), legal_lists[i].end(),
                                                [a](const core::Move& m) { return m.index == a; }) !=
                                   legal_lists[i].end();
                if (!legal) {
                    FIVE_CHECK(item.priors[a] == 0.0f);
                    continue;
                }
                const double expected = w[a] / sum;
                max_prior_diff = std::max(max_prior_diff, std::fabs(expected - static_cast<double>(item.priors[a])));
                prior_sum += static_cast<double>(item.priors[a]);
                if (expected > ref_best) { ref_best = expected; ref_argmax = static_cast<int>(a); }
                if (static_cast<double>(item.priors[a]) > cpp_best) {
                    cpp_best = static_cast<double>(item.priors[a]);
                    cpp_argmax = static_cast<int>(a);
                }
            }
            FIVE_CHECK(std::fabs(prior_sum - 1.0) <= 1e-5);
            if (ref_argmax != cpp_argmax) ++eval_argmax_mismatch;
        }
        FIVE_CHECK(max_prior_diff <= 1e-4);
        FIVE_CHECK(eval_argmax_mismatch == 0);
    }
    std::printf("[A3] parity positions=%zu max_logit_diff=%.3e max_value_diff=%.3e max_prior_diff=%.3e "
                "raw_argmax_mismatch=%d eval_argmax_mismatch=%d\n",
                entries.size(), max_logit_diff, max_value_diff, max_prior_diff, argmax_mismatch,
                eval_argmax_mismatch);
}
#endif

void test_registry_atomic_switch_rollback() {
    service::ModelRegistry registry;
    service::ModelRegistration first = load_model();
    std::string error;
    FIVE_CHECK(registry.register_model(first, &error));
    auto snapshot_first = registry.find("five-freestyle-t0");
    FIVE_CHECK(snapshot_first != nullptr && snapshot_first->model_version == "v001");
    FIVE_CHECK(!registry.register_model(first, &error));  // duplicate rejected
    service::ModelRegistration second = first;
    second.model_version = "v001-switch-test";
    second.display_name = "switched";
    FIVE_CHECK(registry.activate_model(second, &error));
    auto snapshot_second = registry.find("five-freestyle-t0");
    FIVE_CHECK(snapshot_second != nullptr && snapshot_second->model_version == "v001-switch-test");
    FIVE_CHECK(registry.history_depth("five-freestyle-t0") == 1);
    // Old snapshot stays alive and unchanged after the atomic swap.
    FIVE_CHECK(snapshot_first->model_version == "v001");
    auto listed = registry.list();
    FIVE_CHECK(listed.size() == 1 && listed[0].model_version == "v001-switch-test");
    FIVE_CHECK(registry.rollback_model("five-freestyle-t0", &error));
    auto restored = registry.find("five-freestyle-t0");
    FIVE_CHECK(restored != nullptr && restored->model_version == "v001" &&
               restored->model_sha256 == kExpectedSha);
    FIVE_CHECK(registry.history_depth("five-freestyle-t0") == 0);
    FIVE_CHECK(!registry.rollback_model("five-freestyle-t0", &error));
    FIVE_CHECK(!registry.rollback_model("missing-model", &error));
    // Activate on a fresh registry inserts atomically.
    service::ModelRegistry fresh;
    FIVE_CHECK(fresh.activate_model(first, &error));
    FIVE_CHECK(fresh.find("five-freestyle-t0") != nullptr);
}

// Minimal evaluator-consuming engine used only by A3 integration tests. It is
// never registered in the builtin registry and is not a PUCT implementation:
// it evaluates the root once and picks the highest-prior legal move.
class EvaluatorProbeEngine final : public search::ISearchEngine {
public:
    search::EngineCapabilities capabilities() const override {
        search::EngineCapabilities caps;
        caps.engine_id = "onnx-probe";
        caps.engine_version = "1.0.0";
        caps.api_version = kSearchApiVersion;
        caps.depth_semantics = "not_applicable";
        caps.uses_evaluator = true;
        caps.requires_value = true;
        caps.requires_policy = true;
        caps.supports_cancel = true;
        caps.supports_deadline = true;
        caps.supports_progress = false;
        caps.max_simulations_overshoot_bound = 0;
        caps.selection_policy = "visits_desc_action_index_asc";
        caps.threads_supported = false;
        caps.determinism_profile = "single_evaluation";
        return caps;
    }
    Result<search::SearchResult, search::SearchError> search(
        const core::Position& root, const search::SearchConfig&, const search::SearchDependencies& deps,
        search::JobContext& ctx, search::IProgressSink*) override {
        auto fail = [](const char* code, const std::string& message) {
            return Result<search::SearchResult, search::SearchError>::err(search::SearchError{code, message, false});
        };
        if (deps.rules == nullptr || deps.evaluator == nullptr) return fail("internal", "missing rules/evaluator");
        auto legal = deps.rules->legal_moves(root);
        if (legal.is_err()) return fail("internal", "legal_moves failed");
        if (legal.value().empty()) return fail("internal", "terminal root");
        search::EvalRequest request;
        request.position = &root;
        request.rules = deps.rules;
        request.legal_moves = Span<const core::Move>(legal.value().data(), legal.value().size());
        request.request_tag = 1;
        std::vector<search::EvalRequest> requests{request};
        auto eval = deps.evaluator->evaluate_batch(Span<const search::EvalRequest>(requests.data(), requests.size()), ctx);
        if (eval.is_err()) return fail("internal", "evaluation failed: " + eval.error().message);
        const search::EvalItem& item = eval.value().items.at(0);
        core::Move best = legal.value().front();
        double best_prior = -1.0;
        for (const core::Move& move : legal.value()) {
            const double prior = static_cast<double>(item.priors[move.index]);
            if (prior > best_prior || (prior == best_prior && move.index < best.index)) {
                best_prior = prior;
                best = move;
            }
        }
        search::SearchResult result;
        result.best_move = best;
        result.root_value = item.value;
        result.pv = std::vector<core::Move>{best};
        result.stop_reason = search::StopReason::MaxSimulations;
        result.stats.simulations = 1;
        result.stats.nodes = 1;
        result.stats.depth = 0;
        result.stats.elapsed_ms = 1;
        result.stats.nps = 1000.0;
        result.stats.threads_effective = 1;
        result.stats.evaluations = 1;
        const auto caps = capabilities();
        result.engine_id = caps.engine_id;
        result.engine_version = caps.engine_version;
        const auto ecaps = deps.evaluator->capabilities();
        result.evaluator_id = ecaps.evaluator_id;
        result.evaluator_version = ecaps.evaluator_version;
        for (const core::Move& move : legal.value()) {
            search::MoveStat stat;
            stat.move = move;
            stat.visits = 1;
            stat.q = item.value;
            stat.prior = item.priors[move.index];
            stat.score = item.priors[move.index];
            result.candidates.push_back(stat);
        }
        std::sort(result.candidates.begin(), result.candidates.end(),
                  [](const search::MoveStat& a, const search::MoveStat& b) {
                      if (a.prior != b.prior) return a.prior > b.prior;
                      return a.move.index < b.move.index;
                  });
        return Result<search::SearchResult, search::SearchError>::ok(std::move(result));
    }
};

void register_probe_engine(search::EngineRegistry& engines) {
    search::register_builtin_engines(engines);
    search::EngineRegistration probe;
    probe.capabilities = EvaluatorProbeEngine().capabilities();
    probe.display_name = "ONNX evaluator probe (test only)";
    probe.description = "A3 service integration test engine; not a search strength component.";
    probe.factory = [] { return std::unique_ptr<search::ISearchEngine>(new EvaluatorProbeEngine()); };
    std::string error;
    FIVE_CHECK(engines.register_engine(std::move(probe), &error));
}

service::SearchRequest probe_request() {
    service::SearchRequest request;
    request.engine_id = "onnx-probe";
    request.model_id = "five-freestyle-t0";
    request.max_simulations = 1;
    request.time_limit_ms = 1000;
    request.max_depth = 64;
    request.threads = 1;
    request.seed = 7;
    request.max_candidates = 8;
    return request;
}

void test_resolve_search_integration() {
    auto rules = make_ruleset();
    search::EngineRegistry engines;
    register_probe_engine(engines);
    service::ModelRegistry models;
    FIVE_CHECK(service::load_or_activate_onnx_model(models, std::string(kModelDir) + "/manifest.json", {}, nullptr));
    const service::SearchLimits limits = service::default_search_limits();
    const auto difficulties = service::default_difficulties();
    const auto info = rules->info();
    service::RuleCompatibility compat{info.rule_id, info.rule_version, info.config_hash, 1, 225};

    auto resolved = service::resolve_search(probe_request(), limits, engines, models, difficulties, &compat);
    FIVE_CHECK(resolved.is_ok());
    if (resolved.is_ok()) {
        const service::ResolvedSearch& r = resolved.value();
        FIVE_CHECK(!r.fallback_used && r.uses_evaluator && r.evaluator != nullptr);
        FIVE_CHECK(r.engine_id == "onnx-probe" && r.evaluator_id == "onnx-nn" &&
                   r.evaluator_version == "1.0.0");
        FIVE_CHECK(r.model_id == "five-freestyle-t0" && r.model_version == "v001" &&
                   r.model_sha256 == kExpectedSha);
        FIVE_CHECK(r.config.engine_id == "onnx-probe" && r.config.model_id == "five-freestyle-t0" &&
                   r.config.evaluator_id == "onnx-nn");
        auto legal = rules->legal_moves(rules->initial_position());
        FIVE_CHECK(legal.is_ok());
        search::EvalRequest req;
        const core::Position root = rules->initial_position();
        req.position = &root;
        req.rules = rules.get();
        req.legal_moves = Span<const core::Move>(legal.value().data(), legal.value().size());
        search::NullJobContext ctx;
        std::vector<search::EvalRequest> one{req};
        auto evaluated = r.evaluator->evaluate_batch(Span<const search::EvalRequest>(one.data(), one.size()), ctx);
        FIVE_CHECK(evaluated.is_ok() && evaluated.value().items.size() == 1);
        if (evaluated.is_ok()) {
            double sum = 0.0;
            for (float p : evaluated.value().items[0].priors) sum += p;
            FIVE_CHECK(std::fabs(sum - 1.0) <= 1e-5);
        }
    }
    // Rule config hash mismatch -> fallback to classic with model_incompatible.
    {
        service::RuleCompatibility wrong = compat;
        wrong.config_hash = "sha256-cjson-v1:0000000000000000000000000000000000000000000000000000000000000000";
        auto r = service::resolve_search(probe_request(), limits, engines, models, difficulties, &wrong);
        FIVE_CHECK(r.is_ok() && r.value().fallback_used && r.value().fallback_reason == "model_incompatible");
        FIVE_CHECK(r.is_ok() && r.value().engine_id == "classic-mcts" && !r.value().uses_evaluator &&
                   r.value().evaluator == nullptr && r.value().model_id.empty());
    }
    // Loaded model whose manifest says rule_id=renju -> fallback model_incompatible.
    {
        auto dir = make_manifest_variant("renju_rule_resolve", [](Json& manifest) {
            manifest.as_object()["compatibility"].as_object()["rule_id"] = Json("renju");
        });
        service::ModelRegistry renju;
        FIVE_CHECK(service::load_or_activate_onnx_model(renju, (dir / "manifest.json").string(), {}, nullptr));
        auto r = service::resolve_search(probe_request(), limits, engines, renju, difficulties, &compat);
        FIVE_CHECK(r.is_ok() && r.value().fallback_used && r.value().fallback_reason == "model_incompatible");
        FIVE_CHECK(r.is_ok() && r.value().engine_id == "classic-mcts" && r.value().model_id.empty());
    }
    // Unavailable model (corrupt placeholder) -> fallback reason preserved.
    {
        service::ModelRegistry bad;
        service::ModelRegistration placeholder;
        placeholder.model_id = "five-freestyle-t0";
        placeholder.model_version = "v001";
        placeholder.available = false;
        placeholder.unavailable_reason = "model_hash_mismatch";
        placeholder.format = "onnx";
        placeholder.rule_id = "freestyle-gomoku";
        placeholder.rule_version = 1;
        placeholder.rule_config_hash = compat.config_hash;
        std::string error;
        FIVE_CHECK(bad.register_model(std::move(placeholder), &error));
        auto r = service::resolve_search(probe_request(), limits, engines, bad, difficulties, &compat);
        FIVE_CHECK(r.is_ok() && r.value().fallback_used && r.value().fallback_reason == "model_hash_mismatch");
        FIVE_CHECK(r.is_ok() && r.value().engine_id == "classic-mcts" && !r.value().uses_evaluator &&
                   r.value().model_id.empty() && r.value().evaluator_id.empty());
    }
    // Missing model -> model_not_found; classic engine with available model -> evaluator_not_used.
    {
        service::SearchRequest missing = probe_request();
        missing.model_id = "no-such-model";
        auto r = service::resolve_search(missing, limits, engines, models, difficulties, &compat);
        FIVE_CHECK(r.is_ok() && r.value().fallback_used && r.value().fallback_reason == "model_not_found");
        service::SearchRequest classic = probe_request();
        classic.engine_id = "classic-mcts";
        auto rc = service::resolve_search(classic, limits, engines, models, difficulties, &compat);
        FIVE_CHECK(rc.is_ok() && rc.value().fallback_used && rc.value().fallback_reason == "evaluator_not_used");
        FIVE_CHECK(rc.is_ok() && rc.value().engine_id == "classic-mcts" && rc.value().model_id.empty());
    }
}

void test_service_reports_actual_identity_and_fallback() {
    auto rules = make_ruleset();
    search::EngineRegistry engines;
    register_probe_engine(engines);
    service::ModelRegistry models;
    FIVE_CHECK(service::load_or_activate_onnx_model(models, std::string(kModelDir) + "/manifest.json", {}, nullptr));
    service::ServiceOptions options;
    options.engine_registry = &engines;
    options.model_registry = &models;
    service::GameService service(options);
    test::Client client(service, "a3-onnx-test", "five-a3-test");
    FIVE_CHECK(test::resp_ok(client.hello(1)));
    const Json search = test::obj({
        {"engine_id", Json("onnx-probe")}, {"model_id", Json("five-freestyle-t0")},
        {"max_simulations", Json(1)}, {"time_limit_ms", Json(1000)}, {"threads", Json(1)},
        {"seed", Json("5")}, {"max_candidates", Json(4)}});
    Json game = test::make_game_spec(true, search);
    const Json ng = client.request(2, "new_game", test::obj({{"game", game}}));
    FIVE_CHECK(test::resp_ok(ng));
    const std::string session = test::str(test::field(test::resp_data(ng), "state"), "session");
    const Json mv = client.request(3, "make_move", test::obj({{"x", Json(7)}, {"y", Json(7)}, {"expected_version", Json(1)}}), session);
    FIVE_CHECK(test::resp_ok(mv));
    const std::size_t mark = client.mark();
    FIVE_CHECK(test::resp_ok(client.request(4, "request_ai", test::obj({{"expected_version", Json(2)}}), session)));
    Json finished;
    FIVE_CHECK(client.wait_event_after("search_finished", mark, &finished));
    if (test::find(finished, "payload") != nullptr) {
        const Json& stats = test::field(test::field(finished, "payload"), "stats");
        FIVE_CHECK(test::str(stats, "engine_id") == "onnx-probe");
        FIVE_CHECK(test::str(stats, "evaluator_id") == "onnx-nn");
        FIVE_CHECK(test::str(stats, "model_id") == "five-freestyle-t0");
        FIVE_CHECK(test::str(stats, "model_version") == "v001");
        FIVE_CHECK(test::str(stats, "model_sha256") == kExpectedSha);
        FIVE_CHECK(!test::boolean(stats, "fallback_used"));
        FIVE_CHECK(test::u64(stats, "evaluations") == 1);
    }
    Json moved;
    FIVE_CHECK(client.wait_event_after("move_made", mark, &moved));

    // Unavailable model + evaluator-consuming engine -> classic fallback with
    // concrete reason, reported in the search_finished event.
    service::ModelRegistry bad;
    service::ModelRegistration placeholder;
    placeholder.model_id = "five-freestyle-t0";
    placeholder.model_version = "v001";
    placeholder.available = false;
    placeholder.unavailable_reason = "model_hash_mismatch";
    placeholder.format = "onnx";
    placeholder.rule_id = "freestyle-gomoku";
    placeholder.rule_version = 1;
    placeholder.rule_config_hash = rules->info().config_hash;
    std::string error;
    FIVE_CHECK(bad.register_model(std::move(placeholder), &error));
    service::ServiceOptions bad_options;
    bad_options.engine_registry = &engines;
    bad_options.model_registry = &bad;
    service::GameService bad_service(bad_options);
    test::Client client2(bad_service, "a3-onnx-fallback-test", "five-a3-test");
    FIVE_CHECK(test::resp_ok(client2.hello(1)));
    Json fallback_search = test::obj({
        {"engine_id", Json("onnx-probe")}, {"model_id", Json("five-freestyle-t0")},
        {"max_simulations", Json(2)}, {"time_limit_ms", Json(2000)}, {"threads", Json(1)},
        {"seed", Json("5")}});
    Json game2 = test::make_game_spec(true, fallback_search);
    const Json ng2 = client2.request(2, "new_game", test::obj({{"game", game2}}));
    FIVE_CHECK(test::resp_ok(ng2));
    const std::string session2 = test::str(test::field(test::resp_data(ng2), "state"), "session");
    FIVE_CHECK(test::resp_ok(client2.request(3, "make_move", test::obj({{"x", Json(7)}, {"y", Json(7)}, {"expected_version", Json(1)}}), session2)));
    const std::size_t mark2 = client2.mark();
    FIVE_CHECK(test::resp_ok(client2.request(4, "request_ai", test::obj({{"expected_version", Json(2)}}), session2)));
    Json finished2;
    FIVE_CHECK(client2.wait_event_after("search_finished", mark2, &finished2));
    if (test::find(finished2, "payload") != nullptr) {
        const Json& stats = test::field(test::field(finished2, "payload"), "stats");
        FIVE_CHECK(test::str(stats, "engine_id") == "classic-mcts");
        FIVE_CHECK(test::boolean(stats, "fallback_used"));
        FIVE_CHECK(test::str(stats, "fallback_reason") == "model_hash_mismatch");
        FIVE_CHECK(test::field(stats, "model_id").is_null());
        const Json* evaluator_id = test::find(stats, "evaluator_id");
        FIVE_CHECK(evaluator_id == nullptr || evaluator_id->is_null());
      }
}

}  // namespace

int main() {
    try {
        test_manifest_loader_and_validation();
#ifdef FIVE_A3_PARITY_FIXTURE
        test_ort_parity_against_python_fixture();
#else
        std::printf("[A3] parity fixture not compiled in; skipping C++ vs Python parity checks\n");
#endif
        test_registry_atomic_switch_rollback();
        test_resolve_search_integration();
        test_service_reports_actual_identity_and_fallback();
    } catch (const std::exception& e) {
        std::fprintf(stderr, "FATAL: %s\n", e.what());
        return 2;
    }
    if (five::test::failures != 0) {
        std::fprintf(stderr, "onnx_inference_test FAILED: %d check(s)\n", five::test::failures);
        return 1;
    }
    std::printf("onnx_inference_test PASS\n");
    return 0;
}
