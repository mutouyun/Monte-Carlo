// P4A A3 ONNX Runtime CPU latency probe (optional target, not part of runtime).
// Usage: five_onnx_bench --model-dir DIR [--warmup 30] [--runs 300] [--threads 4,1]
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>
#include <vector>

#include "five/core/encoding.hpp"
#include "five/core/position.hpp"
#include "five/core/rule_config.hpp"
#include "five/core/rule_plugin.hpp"
#include "five/core/ruleset.hpp"
#include "five/search/onnx_evaluator.hpp"
#include "five/search/onnx_runtime_backend.hpp"
#include "five/service/onnx_model_loader.hpp"

namespace {

double percentile(std::vector<double> values, double q) {
    if (values.empty()) return 0.0;
    std::sort(values.begin(), values.end());
    double rank = std::ceil(q * static_cast<double>(values.size()));
    std::size_t index = static_cast<std::size_t>(rank);
    if (index < 1) index = 1;
    if (index > values.size()) index = values.size();
    return values[index - 1];
}

int parse_int(const char* text) {
    char* end = nullptr;
    const long value = std::strtol(text, &end, 10);
    if (end == text || *end != '\0' || value <= 0) throw std::runtime_error("invalid integer argument");
    return static_cast<int>(value);
}

}  // namespace

int main(int argc, char** argv) {
    try {
        std::string model_dir;
        int warmup = 30;
        int runs = 300;
        std::vector<int> thread_counts{4, 1};
        for (int i = 1; i < argc; ++i) {
            const std::string arg = argv[i];
            if (arg == "--model-dir" && i + 1 < argc) model_dir = argv[++i];
            else if (arg == "--warmup" && i + 1 < argc) warmup = parse_int(argv[++i]);
            else if (arg == "--runs" && i + 1 < argc) runs = parse_int(argv[++i]);
            else if (arg == "--threads" && i + 1 < argc) {
                thread_counts.clear();
                std::string text = argv[++i];
                std::size_t start = 0;
                while (start <= text.size()) {
                    const std::size_t comma = text.find(',', start);
                    const std::string part = text.substr(start, comma == std::string::npos ? std::string::npos : comma - start);
                    if (!part.empty()) thread_counts.push_back(parse_int(part.c_str()));
                    if (comma == std::string::npos) break;
                    start = comma + 1;
                }
            } else {
                std::fprintf(stderr, "usage: five_onnx_bench --model-dir DIR [--warmup N] [--runs N] [--threads 4,1]\n");
                return 2;
            }
        }
        if (model_dir.empty()) {
            std::fprintf(stderr, "--model-dir is required\n");
            return 2;
        }
        auto rules_result = five::core::RuleRegistry::builtin().create_ruleset("freestyle-gomoku", 1, five::core::RuleConfig{});
        if (rules_result.is_err()) throw std::runtime_error("cannot create ruleset");
        std::shared_ptr<const five::core::RuleSet> rules(std::move(rules_result.value()));
        const five::core::Position root = rules->initial_position();
        auto encoded = five::core::encode_features_v1(root);
        if (encoded.is_err()) throw std::runtime_error("encoding failed");
        const std::vector<float>& one = encoded.value();
        std::vector<float> batch8;
        for (int i = 0; i < 8; ++i) batch8.insert(batch8.end(), one.begin(), one.end());

        for (const int threads : thread_counts) {
            five::service::OnnxModelLoadOptions options;
            options.intra_op_threads = threads;
            options.inter_op_threads = 1;
            auto loaded = five::service::load_onnx_model_registration(model_dir + "/manifest.json", options);
            if (loaded.is_err()) throw std::runtime_error("load failed: " + loaded.error().code + " " + loaded.error().message);
            std::unique_ptr<five::search::IEvaluator> evaluator = loaded.value().evaluator_factory();
            auto* onnx = dynamic_cast<five::search::OnnxNNEvaluator*>(evaluator.get());
            if (onnx == nullptr) throw std::runtime_error("unexpected evaluator type");
            const auto caps = onnx->backend()->capabilities();
            if (threads == thread_counts.front()) {
                std::printf("{\"event\":\"backend\",\"backend_id\":\"%s\",\"backend_version\":\"%s\","
                            "\"provider\":\"%s\",\"opset\":%u,\"ir_version\":%u,\"model_sha256\":\"%s\"}\n",
                            caps.backend_id.c_str(), caps.backend_version.c_str(), caps.execution_provider.c_str(),
                            caps.opset, caps.ir_version, loaded.value().model_sha256.c_str());
            }
            for (const int batch : {1, 8}) {
                const std::vector<float>& features = batch == 1 ? one : batch8;
                five::search::NullJobContext ctx;
                for (int i = 0; i < warmup; ++i) {
                    auto r = onnx->backend()->infer(five::Span<const float>(features.data(), features.size()),
                                                    static_cast<std::uint32_t>(batch), ctx);
                    if (r.is_err()) throw std::runtime_error("warmup inference failed");
                }
                std::vector<double> times_ms;
                times_ms.reserve(runs);
                for (int i = 0; i < runs; ++i) {
                    const auto start = std::chrono::steady_clock::now();
                    auto r = onnx->backend()->infer(five::Span<const float>(features.data(), features.size()),
                                                    static_cast<std::uint32_t>(batch), ctx);
                    const auto end = std::chrono::steady_clock::now();
                    if (r.is_err()) throw std::runtime_error("inference failed");
                    times_ms.push_back(std::chrono::duration<double, std::milli>(end - start).count());
                }
                double sum = 0.0;
                for (double t : times_ms) sum += t;
                std::vector<double> sorted = times_ms;
                std::sort(sorted.begin(), sorted.end());
                const double p50 = percentile(times_ms, 0.50);
                const double p95 = percentile(times_ms, 0.95);
                std::printf("{\"event\":\"latency\",\"threads\":%d,\"batch\":%d,\"warmup\":%d,\"runs\":%d,"
                            "\"p50_ms\":%.6f,\"p95_ms\":%.6f,\"min_ms\":%.6f,\"max_ms\":%.6f,\"mean_ms\":%.6f,"
                            "\"per_item_p50_ms\":%.6f,\"per_item_p95_ms\":%.6f}\n",
                            threads, batch, warmup, runs, p50, p95, sorted.front(), sorted.back(), sum / runs,
                            p50 / batch, p95 / batch);
            }
        }
        return 0;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "five_onnx_bench: %s\n", e.what());
        return 2;
    }
}
