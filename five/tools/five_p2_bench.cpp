// P2 ClassicMctsEngine benchmark (five.bench/1 self-describing JSON).
// Workloads: fixed simulation budgets (threads=1/4), fixed time budget,
// tactical vs uniform rollout, and a fixed-seed self-play step/latency run.
// Compare with P0 archived hardware/legacy MCTS numbers in
// docs/p2-service-protocol/benchmark-and-robustness.md.
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <memory>
#include <stdexcept>
#include <string>
#include <thread>
#include <variant>
#include <vector>

#ifdef _WIN32
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <windows.h>
#  include <psapi.h>
#endif

#include "core/json.hpp"
#include "five/core/position.hpp"
#include "five/core/rule_config.hpp"
#include "five/core/rule_plugin.hpp"
#include "five/core/ruleset.hpp"
#include "five/search/classic_mcts.hpp"
#include "five/search/engine_registry.hpp"
#include "five/search/search_config.hpp"

using five::core::detail::Json;
using JsonObject = Json::Object;
using JsonArray = Json::Array;

namespace {

std::uint64_t peak_working_set_bytes() {
#ifdef _WIN32
    PROCESS_MEMORY_COUNTERS counters{};
    if (GetProcessMemoryInfo(GetCurrentProcess(), &counters, sizeof(counters))) {
        return static_cast<std::uint64_t>(counters.PeakWorkingSetSize);
    }
#endif
    return 0;
}

std::string utc_now() {
    const std::time_t now = std::time(nullptr);
    std::tm tm{};
#ifdef _WIN32
    gmtime_s(&tm, &now);
#else
    gmtime_r(&now, &tm);
#endif
    char buffer[32];
    std::strftime(buffer, sizeof(buffer), "%Y-%m-%dT%H:%M:%SZ", &tm);
    return buffer;
}

std::string stop_reason_string(five::search::StopReason reason) {
    return five::search::to_string(reason);
}

double percentile(const std::vector<double>& sorted, double p) {
    if (sorted.empty()) return 0.0;
    if (sorted.size() == 1) return sorted.front();
    const double index = p * static_cast<double>(sorted.size() - 1);
    const std::size_t lo = static_cast<std::size_t>(std::floor(index));
    const std::size_t hi = static_cast<std::size_t>(std::ceil(index));
    if (lo == hi) return sorted[lo];
    const double t = index - static_cast<double>(lo);
    return sorted[lo] * (1.0 - t) + sorted[hi] * t;
}

Json latency_summary(std::vector<double>& values) {
    std::sort(values.begin(), values.end());
    double sum = 0.0;
    for (double v : values) sum += v;
    JsonObject out;
    out["count"] = Json(values.size());
    out["min"] = Json(values.empty() ? 0.0 : values.front());
    out["p50"] = Json(percentile(values, 0.50));
    out["p95"] = Json(percentile(values, 0.95));
    out["max"] = Json(values.empty() ? 0.0 : values.back());
    out["mean"] = Json(values.empty() ? 0.0 : sum / static_cast<double>(values.size()));
    return Json(std::move(out));
}

struct RepeatResult {
    double latency_ms = 0.0;
    std::uint64_t simulations = 0;
    std::uint64_t nodes = 0;
    std::uint32_t depth = 0;
    double nps = 0.0;
    std::uint32_t threads_effective = 0;
    std::string stop_reason;
    std::uint32_t best_move = 9999;
};

struct WorkloadResult {
    std::string name;
    Json config;
    std::string note;
    std::vector<RepeatResult> repeats;
};

five::core::Position make_root(const five::core::RuleSet& rules) {
    five::core::Position position = rules.initial_position();
    for (const auto& [x, y] : std::vector<std::pair<std::uint32_t, std::uint32_t>>{{7, 7}, {8, 8}}) {
        auto applied = rules.apply(position, five::core::Move::from_xy(x, y, rules.geometry()));
        if (applied.is_err()) throw std::runtime_error("bench root move failed");
        position = applied.value();
    }
    return position;
}

WorkloadResult run_workload(const std::string& name, const five::core::RuleSet& rules,
                            const five::core::Position& root, five::search::SearchConfig config, int repeats,
                            const std::string& note) {
    WorkloadResult out;
    out.name = name;
    out.note = note;
    JsonObject config_json;
    config_json["schema_version"] = Json(config.schema_version);
    config_json["engine_id"] = Json(config.engine_id);
    if (config.time_limit_ms) config_json["time_limit_ms"] = Json(*config.time_limit_ms);
    if (config.max_simulations) config_json["max_simulations"] = Json(*config.max_simulations);
    if (config.max_depth) config_json["max_depth"] = Json(*config.max_depth);
    config_json["threads"] = Json(config.threads);
    config_json["max_candidates"] = Json(config.max_candidates);
    if (config.seed) config_json["seed"] = Json(std::to_string(*config.seed));
    JsonObject options;
    for (const auto& kv : config.engine_options) {
        if (std::holds_alternative<bool>(kv.second)) options[kv.first] = Json(std::get<bool>(kv.second));
        else if (std::holds_alternative<std::string>(kv.second)) options[kv.first] = Json(std::get<std::string>(kv.second));
        else if (std::holds_alternative<std::uint64_t>(kv.second)) options[kv.first] = Json(std::get<std::uint64_t>(kv.second));
        else if (std::holds_alternative<std::int64_t>(kv.second)) options[kv.first] = Json(static_cast<std::uint64_t>(std::get<std::int64_t>(kv.second)));
        else options[kv.first] = Json(std::get<double>(kv.second));
    }
    if (!options.empty()) config_json["engine_options"] = Json(std::move(options));
    out.config = Json(std::move(config_json));
    for (int i = 0; i < repeats; ++i) {
        auto engine = five::search::make_classic_mcts_engine();
        five::search::SearchDependencies deps;
        deps.rules = &rules;
        five::search::NullJobContext ctx;
        const auto start = std::chrono::steady_clock::now();
        auto result = engine->search(root, config, deps, ctx, nullptr);
        const auto wall_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
        if (result.is_err()) throw std::runtime_error("bench search failed: " + result.error().message);
        const auto& r = result.value();
        RepeatResult repeat;
        repeat.latency_ms = wall_ms;
        repeat.simulations = r.stats.simulations;
        repeat.nodes = r.stats.nodes;
        repeat.depth = r.stats.depth;
        repeat.nps = r.stats.nps;
        repeat.threads_effective = r.stats.threads_effective;
        repeat.stop_reason = stop_reason_string(r.stop_reason);
        if (r.best_move.has_value()) repeat.best_move = r.best_move->index;
        out.repeats.push_back(repeat);
    }
    return out;
}

}  // namespace

int main() {
    try {
        auto rules_result = five::core::RuleRegistry::builtin().create_ruleset(
            "freestyle-gomoku", 1, five::core::RuleConfig{});
        if (rules_result.is_err()) {
            std::fprintf(stderr, "cannot create ruleset\n");
            return 2;
        }
        std::shared_ptr<const five::core::RuleSet> rules(std::move(rules_result.value()));
        const five::core::Position root = make_root(*rules);
        const std::uint64_t seed = 20261227;

        five::search::SearchConfig tactical;
        tactical.schema_version = 1;
        tactical.engine_id = "classic-mcts";
        tactical.seed = seed;
        tactical.threads = 1;
        tactical.max_simulations = 200;
        tactical.max_candidates = 8;
        tactical.engine_options["rollout_policy"] = std::string("tactical");

        five::search::SearchConfig uniform = tactical;
        uniform.engine_options["rollout_policy"] = std::string("uniform");

        five::search::SearchConfig threads4 = tactical;
        threads4.threads = 4;
        threads4.max_simulations = 1000;

        five::search::SearchConfig time_budget;
        time_budget.schema_version = 1;
        time_budget.engine_id = "classic-mcts";
        time_budget.seed = seed;
        time_budget.threads = 1;
        time_budget.time_limit_ms = 200;
        time_budget.max_candidates = 8;
        time_budget.engine_options["rollout_policy"] = std::string("tactical");

        std::vector<WorkloadResult> workloads;
        workloads.push_back(run_workload("sims_200_t1_tactical", *rules, root, tactical, 7,
                                         "fixed 200 simulations, threads=1, default tactical rollout"));
        workloads.push_back(run_workload("sims_200_t1_uniform", *rules, root, uniform, 7,
                                         "fixed 200 simulations, threads=1, uniform rollout (comparison only)"));
        workloads.push_back(run_workload("sims_1000_t4_tactical", *rules, root, threads4, 5,
                                         "fixed 1000 simulations, threads=4 (root-parallel trees merged)"));
        workloads.push_back(run_workload("time_200ms_t1_tactical", *rules, root, time_budget, 5,
                                         "soft 200 ms time budget, threads=1"));

        // Fixed-seed self-play step/latency workload (32 sims/move, threads=1).
        struct SelfPlaySummary {
            int plies = 0;
            std::string result = "ongoing";
            std::uint64_t total_simulations = 0;
            double total_ms = 0.0;
            std::uint64_t final_hash = 0;
            std::vector<double> move_ms;
        };
        auto selfplay = [&]() {
            SelfPlaySummary summary;
            five::core::Position position = rules->initial_position();
            for (int ply = 0; ply < 225; ++ply) {
                if (rules->terminal(position).is_terminal()) break;
                five::search::SearchConfig step;
                step.schema_version = 1;
                step.engine_id = "classic-mcts";
                step.seed = seed + static_cast<std::uint64_t>(ply);
                step.threads = 1;
                step.max_simulations = 32;
                step.max_candidates = 8;
                five::search::ClassicMctsEngine engine;
                five::search::SearchDependencies deps;
                deps.rules = rules.get();
                five::search::NullJobContext ctx;
                const auto start = std::chrono::steady_clock::now();
                auto result = engine.search(position, step, deps, ctx, nullptr);
                summary.move_ms.push_back(
                    std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
                if (result.is_err() || !result.value().best_move.has_value()) break;
                summary.total_simulations += result.value().stats.simulations;
                auto applied = rules->apply(position, *result.value().best_move);
                if (applied.is_err()) break;
                position = applied.value();
                ++summary.plies;
            }
            summary.total_ms = 0.0;
            for (double ms : summary.move_ms) summary.total_ms += ms;
            summary.final_hash = position.position_hash();
            const auto terminal = rules->terminal(position);
            if (terminal.status == five::core::GameStatus::Win && terminal.winner.has_value()) {
                summary.result = five::core::to_string(*terminal.winner);
            } else if (terminal.status == five::core::GameStatus::Draw) {
                summary.result = "draw";
            }
            return summary;
        };
        const SelfPlaySummary selfplay_summary = selfplay();

        JsonObject bench;
        bench["schema"] = Json("five.bench/1");
        bench["kind"] = Json("p2-classic-mcts-bench");
        bench["created_at"] = Json(utc_now());
        JsonObject environment;
        environment["os"] = Json("Windows");
        environment["logical_cores"] = Json(std::thread::hardware_concurrency());
        environment["compiler"] = Json(FIVE_COMPILER);
        environment["build_type"] = Json(FIVE_BUILD_TYPE);
        environment["build_preset"] = Json(FIVE_BUILD_PRESET);
        environment["build_flags"] = Json(FIVE_BUILD_FLAGS);
        environment["cmake_version"] = Json(FIVE_CMAKE_VERSION);
        environment["ninja_version"] = Json(FIVE_NINJA_VERSION);
        environment["git_commit"] = Json(FIVE_GIT_COMMIT);
        environment["git_short"] = Json(FIVE_GIT_SHORT);
        environment["git_branch"] = Json(FIVE_GIT_BRANCH);
        environment["git_dirty"] = Json(FIVE_GIT_DIRTY);
        bench["environment"] = Json(std::move(environment));
        JsonObject engine;
        engine["engine_id"] = Json("classic-mcts");
        engine["engine_version"] = Json("1.0.0");
        engine["depth_semantics"] = Json("upper_bound");
        engine["default_rollout_policy"] = Json("tactical");
        bench["engine"] = Json(std::move(engine));
        {
            JsonObject opts;
            opts["rollout_policy"] = Json("tactical|uniform");
            opts["rollout_depth"] = Json("0..64 (default 8)");
            bench["engine"].as_object()["rollout_options"] = Json(std::move(opts));
        }
        JsonArray workload_array;
        for (const WorkloadResult& workload : workloads) {
            JsonObject item;
            item["name"] = Json(workload.name);
            item["note"] = Json(workload.note);
            item["config"] = workload.config;
            std::vector<double> latencies, simulations, nodes, nps;
            std::uint64_t best_move = 0;
            bool first = true;
            JsonArray raw;
            for (const RepeatResult& repeat : workload.repeats) {
                JsonObject r;
                r["latency_ms"] = Json(repeat.latency_ms);
                r["simulations"] = Json(repeat.simulations);
                r["nodes"] = Json(repeat.nodes);
                r["depth"] = Json(repeat.depth);
                r["nps"] = Json(repeat.nps);
                r["threads_effective"] = Json(repeat.threads_effective);
                r["stop_reason"] = Json(repeat.stop_reason);
                if (repeat.best_move != 9999) r["best_move"] = Json(repeat.best_move);
                raw.emplace_back(std::move(r));
                latencies.push_back(repeat.latency_ms);
                simulations.push_back(static_cast<double>(repeat.simulations));
                nodes.push_back(static_cast<double>(repeat.nodes));
                nps.push_back(repeat.nps);
                if (first) {
                    best_move = repeat.best_move;
                    first = false;
                }
            }
            item["raw"] = Json(std::move(raw));
            JsonObject summary;
            summary["latency_ms"] = latency_summary(latencies);
            summary["simulations"] = latency_summary(simulations);
            summary["nodes"] = latency_summary(nodes);
            summary["nps"] = latency_summary(nps);
            summary["best_move_stable"] = Json(best_move != 9999);
            item["summary"] = Json(std::move(summary));
            workload_array.emplace_back(std::move(item));
        }
        bench["workloads"] = Json(std::move(workload_array));
        {
            JsonObject sp;
            sp["name"] = Json("selfplay_fixed_seed_32sims");
            sp["note"] = Json("deterministic self-play, 32 simulations per move, threads=1, seed=20261227+ply");
            sp["plies"] = Json(selfplay_summary.plies);
            sp["result"] = Json(selfplay_summary.result);
            sp["total_simulations"] = Json(selfplay_summary.total_simulations);
            sp["total_engine_ms"] = Json(selfplay_summary.total_ms);
            sp["final_hash"] = Json(
                [&] {
                    char buffer[17];
                    std::snprintf(buffer, sizeof(buffer), "%016llx",
                                  static_cast<unsigned long long>(selfplay_summary.final_hash));
                    return std::string(buffer);
                }());
            std::vector<double> step_ms = selfplay_summary.move_ms;
            sp["per_move_latency_ms"] = latency_summary(step_ms);
            bench["selfplay"] = Json(std::move(sp));
        }
        bench["peak_working_set_bytes"] = Json(peak_working_set_bytes());
        bench["notes"] = Json(
            "P2 benchmark. Compare with P0 archived legacy MCTS numbers (hardware/CPU/compiler recorded) in "
            "docs/p2-service-protocol/benchmark-and-robustness.md. Latency is wall-clock around engine->search; "
            "selfplay counts deterministic engine time only. Uniform rollout is kept for comparison only; "
            "tactical is the default gate policy.");
        std::printf("%s\n", Json(std::move(bench)).dump().c_str());
        return 0;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "five_p2_bench error: %s\n", e.what());
        return 2;
    }
}
