// P4A A1 offline training data generator (headless, optional build).
//
// Generates finished freestyle-gomoku games by running the existing
// ClassicMctsEngine at every position (both sides, every move). Each move
// stores the COMPLETE root visit distribution as
// `moves[i].root_visits = [[action_index, visits], ...]` with
// `moves[i].trace_scope = "full_root"` (and a record-level `trace_scope`),
// while keeping the P2 training-compatible field names
// `visits/root_value/simulations`. `visits` keeps the P2 candidate semantics
// (visits descending, action_index ascending, at most max_candidates); because
// max_candidates is fixed to the full action space 225 its SET equals the
// full-root support, but its ORDER follows the candidate rule rather than
// action_index order. `elapsed_ms` is omitted by default so identical
// seed/options/created-at produce byte-identical games.jsonl and
// samples.jsonl; pass --emit-timing to include real engine timing
// (non-reproducible bytes).
//
// Rules/terminal checks are delegated to five::core::RuleSet; every generated
// record is replayed with five::core::replay_game_record before it is written.
// Build: cmake --preset p4a-release (FIVE_BUILD_TRAINING_TOOLS=ON); the target
// is NOT part of five_core/five_search or the runtime service.
#include <algorithm>
#include <chrono>
#include <cerrno>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <memory>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "core/json.hpp"
#include "five/core/game_record.hpp"
#include "five/core/position.hpp"
#include "five/core/rule_config.hpp"
#include "five/core/rule_plugin.hpp"
#include "five/core/ruleset.hpp"
#include "five/core/sha256.hpp"
#include "five/search/engine_registry.hpp"
#include "five/search/job_context.hpp"
#include "five/search/search_config.hpp"
#include "five/search/search_engine.hpp"
#include "five/version.hpp"

using Json = five::core::detail::Json;
using JsonObject = Json::Object;
using JsonArray = Json::Array;

namespace {

constexpr std::uint32_t kActionSpace = 225;
constexpr std::uint64_t kGolden = 0x9E3779B97F4A7C15ULL;
constexpr std::uint64_t kSeedStride = 0xD1B54A32D192ED03ULL;

struct Options {
    std::string out_dir;
    std::string dataset_id = "five-freestyle-a1-train";
    std::string created_at;
    std::string rollout_policy = "tactical";
    std::string move_selection = "argmax";
    std::uint32_t games = 1;
    std::uint64_t simulations = 200;
    std::uint64_t master_seed = 20261227;
    std::uint32_t threads = 1;
    std::uint32_t game_index_offset = 0;
    double policy_temperature = 1.0;
    bool emit_timing = false;
};

void usage() {
    std::fprintf(stderr,
                 "five_train_gen --out DIR [--games N] [--simulations S] [--seed M] [--dataset-id ID]\n"
                 "               [--threads 1] [--rollout-policy tactical|uniform]\n"
                 "               [--move-selection argmax|temperature] [--policy-temperature T]\n"
                 "               [--game-index-offset N] [--emit-timing]\n"
                 "               [--created-at YYYY-MM-DDTHH:MM:SSZ]\n");
}

std::uint64_t mix64(std::uint64_t z) noexcept {
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
    return z ^ (z >> 31);
}

std::uint64_t derive_game_seed(std::uint64_t master_seed, std::uint64_t game_index) noexcept {
    return mix64(master_seed ^ (game_index * kGolden));
}

std::uint64_t derive_move_seed(std::uint64_t game_seed, std::uint64_t ply) noexcept {
    return mix64(game_seed ^ (ply * kSeedStride));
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

std::string hex16(std::uint64_t value) {
    char buffer[17];
    std::snprintf(buffer, sizeof(buffer), "%016llx", static_cast<unsigned long long>(value));
    return buffer;
}

Json parse_json(const std::string& text) {
    Json value;
    std::string error;
    if (!Json::parse(text, value, error)) throw std::runtime_error("JSON parse failed: " + error);
    return value;
}

Json pair_u64_json(const std::vector<std::pair<std::uint32_t, std::uint64_t>>& pairs) {
    JsonArray array;
    for (const auto& [index, count] : pairs) {
        JsonArray pair;
        pair.emplace_back(Json(index));
        pair.emplace_back(Json(count));
        array.emplace_back(Json(std::move(pair)));
    }
    return Json(std::move(array));
}

Json pair_prob_json(const std::vector<std::pair<std::uint32_t, double>>& pairs) {
    JsonArray array;
    for (const auto& [index, probability] : pairs) {
        JsonArray pair;
        pair.emplace_back(Json(index));
        pair.emplace_back(Json(probability));
        array.emplace_back(Json(std::move(pair)));
    }
    return Json(std::move(array));
}

std::vector<std::pair<std::uint32_t, double>> normalized_policy(
    const std::vector<std::pair<std::uint32_t, std::uint64_t>>& visits, double temperature) {
    std::vector<std::pair<std::uint32_t, double>> weighted;
    double total = 0.0;
    for (const auto& [index, count] : visits) {
        const double weight = std::pow(static_cast<double>(count), 1.0 / temperature);
        weighted.emplace_back(index, weight);
        total += weight;
    }
    if (!(total > 0.0)) throw std::runtime_error("empty root visits for policy target");
    for (auto& item : weighted) item.second /= total;
    return weighted;
}

struct MoveTrace {
    std::vector<std::pair<std::uint32_t, std::uint64_t>> root_visits;
    std::vector<std::pair<std::uint32_t, std::uint64_t>> candidate_visits;
    std::optional<double> root_value;
    std::uint64_t simulations = 0;
    std::uint64_t elapsed_ms = 0;
};

// A1 v0.4: root_visits is the complete sparse root table ordered by strictly
// ascending action_index. visits keeps the P2 candidate order (visits
// descending, then action_index ascending) and is at most max_candidates long.
void check_root_visits(const std::vector<std::pair<std::uint32_t, std::uint64_t>>& visits) {
    if (visits.empty()) throw std::runtime_error("root_visits is empty");
    for (std::size_t i = 0; i < visits.size(); ++i) {
        if (visits[i].first >= kActionSpace) throw std::runtime_error("root_visits action_index out of range");
        if (visits[i].second == 0) throw std::runtime_error("root_visits contains a zero count");
        if (i > 0 && !(visits[i - 1].first < visits[i].first)) {
            throw std::runtime_error("root_visits is not strictly ascending by action_index");
        }
    }
}

void check_candidate_visits(const std::vector<std::pair<std::uint32_t, std::uint64_t>>& candidates,
                            std::size_t max_candidates) {
    if (candidates.empty()) throw std::runtime_error("visits is empty");
    if (candidates.size() > max_candidates) throw std::runtime_error("visits exceeds max_candidates");
    for (std::size_t i = 0; i < candidates.size(); ++i) {
        if (candidates[i].second == 0) throw std::runtime_error("visits contains a zero count");
        if (i > 0) {
            const auto& prev = candidates[i - 1];
            const auto& cur = candidates[i];
            const bool ordered = prev.second > cur.second ||
                                 (prev.second == cur.second && prev.first < cur.first);
            if (!ordered) {
                throw std::runtime_error("visits is not in P2 candidate order (visits desc, action_index asc)");
            }
        }
    }
}

void check_visits_subset(const std::vector<std::pair<std::uint32_t, std::uint64_t>>& root_visits,
                         const std::vector<std::pair<std::uint32_t, std::uint64_t>>& candidates) {
    for (const auto& [index, count] : candidates) {
        const auto it = std::lower_bound(root_visits.begin(), root_visits.end(), index,
                                         [](const auto& pair, std::uint32_t value) { return pair.first < value; });
        if (it == root_visits.end() || it->first != index || it->second != count) {
            throw std::runtime_error("visits is not a same-count subset of root_visits");
        }
    }
}

// Fixed witness for the two different orderings: root order is action_index
// ascending, candidate order is visits descending then action_index ascending.
// Keeps the CTest smoke fast while still failing if either ordering regresses.
void self_test_trace_orders() {
    const std::vector<std::pair<std::uint32_t, std::uint64_t>> root = {
        {0, 1}, {1, 4}, {2, 2}, {3, 4}, {4, 3}};
    check_root_visits(root);
    std::vector<std::pair<std::uint32_t, std::uint64_t>> candidates = root;
    std::sort(candidates.begin(), candidates.end(), [](const auto& a, const auto& b) {
        if (a.second != b.second) return a.second > b.second;
        return a.first < b.first;
    });
    check_candidate_visits(candidates, 5);
    check_visits_subset(root, candidates);
    const std::uint32_t expected[5] = {1, 3, 4, 2, 0};
    if (candidates.size() != 5) throw std::runtime_error("self test: candidate size");
    for (std::size_t i = 0; i < 5; ++i) {
        if (candidates[i].first != expected[i]) {
            throw std::runtime_error("self test: candidate order must be visits desc, action_index asc");
        }
    }
    candidates.resize(3);
    check_candidate_visits(candidates, 3);
    check_visits_subset(root, candidates);
    bool rejected = false;
    try {
        check_candidate_visits(root, 5);
    } catch (const std::runtime_error&) {
        rejected = true;
    }
    if (!rejected) throw std::runtime_error("self test: unsorted visits were not rejected");
}

struct SampleData {
    std::uint32_t ply = 0;
    std::string side;
    std::vector<int> board;
    std::optional<std::uint32_t> last_move;
    std::vector<std::pair<std::uint32_t, double>> policy;
    int z = 0;
    std::optional<double> root_value;
};

struct GameOut {
    Json record;
    std::vector<SampleData> samples;
    std::string winner;
};

bool parse_u64(const std::string& text, std::uint64_t& out) {
    if (text.empty()) return false;
    errno = 0;
    char* end = nullptr;
    const unsigned long long value = std::strtoull(text.c_str(), &end, 10);
    if (errno != 0 || end == text.c_str() || *end != '\0') return false;
    out = static_cast<std::uint64_t>(value);
    return true;
}

Options parse_args(int argc, char** argv) {
    Options options;
    auto value_after = [&](int& index) -> std::string {
        if (index + 1 >= argc) throw std::runtime_error("missing value for " + std::string(argv[index]));
        return argv[++index];
    };
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--out") options.out_dir = value_after(i);
        else if (arg == "--dataset-id") options.dataset_id = value_after(i);
        else if (arg == "--created-at") options.created_at = value_after(i);
        else if (arg == "--rollout-policy") options.rollout_policy = value_after(i);
        else if (arg == "--move-selection") options.move_selection = value_after(i);
        else if (arg == "--games") {
            std::uint64_t v = 0;
            if (!parse_u64(value_after(i), v) || v < 1 || v > 100000) throw std::runtime_error("bad --games");
            options.games = static_cast<std::uint32_t>(v);
        } else if (arg == "--game-index-offset") {
            std::uint64_t v = 0;
            if (!parse_u64(value_after(i), v) || v > 1000000) throw std::runtime_error("bad --game-index-offset");
            options.game_index_offset = static_cast<std::uint32_t>(v);
        } else if (arg == "--simulations") {
            std::uint64_t v = 0;
            if (!parse_u64(value_after(i), v) || v < 1 || v > 5000000) throw std::runtime_error("bad --simulations");
            options.simulations = v;
        } else if (arg == "--seed") {
            std::uint64_t v = 0;
            if (!parse_u64(value_after(i), v)) throw std::runtime_error("bad --seed");
            options.master_seed = v;
        } else if (arg == "--threads") {
            std::uint64_t v = 0;
            if (!parse_u64(value_after(i), v) || v < 1 || v > 64) throw std::runtime_error("bad --threads");
            options.threads = static_cast<std::uint32_t>(v);
        } else if (arg == "--policy-temperature") {
            options.policy_temperature = std::stod(value_after(i));
            if (!(options.policy_temperature > 0.0)) throw std::runtime_error("bad --policy-temperature");
        } else if (arg == "--emit-timing") {
            options.emit_timing = true;
        } else if (arg == "--help" || arg == "-h") {
            usage();
            std::exit(0);
        } else {
            throw std::runtime_error("unknown argument: " + arg);
        }
    }
    if (options.out_dir.empty()) throw std::runtime_error("--out DIR is required");
    if (options.rollout_policy != "tactical" && options.rollout_policy != "uniform") {
        throw std::runtime_error("--rollout-policy must be tactical or uniform");
    }
    if (options.move_selection != "argmax" && options.move_selection != "temperature") {
        throw std::runtime_error("--move-selection must be argmax or temperature");
    }
    if (options.created_at.empty()) options.created_at = utc_now();
    return options;
}

std::shared_ptr<const five::core::RuleSet> make_ruleset() {
    auto result = five::core::RuleRegistry::builtin().create_ruleset("freestyle-gomoku", 1,
                                                                   five::core::RuleConfig{});
    if (result.is_err()) throw std::runtime_error("cannot create freestyle-gomoku ruleset: " + result.error().message);
    return std::shared_ptr<const five::core::RuleSet>(std::move(result.value()));
}

GameOut generate_game(const five::core::RuleSet& rules, const Options& options, std::uint32_t game_index,
                      std::unique_ptr<five::search::ISearchEngine>& engine) {
    const std::string policy_string = options.rollout_policy;
    const std::string engine_id = "classic-mcts";
    const std::string engine_version = engine->capabilities().engine_version;
    const std::uint64_t game_seed = derive_game_seed(options.master_seed, game_index);
    five::core::Position position = rules.initial_position();
    std::vector<five::core::Move> moves;
    std::vector<MoveTrace> traces;
    std::vector<SampleData> samples;

    for (std::uint32_t ply = 0; ply < kActionSpace; ++ply) {
        const five::core::TerminalState terminal = rules.terminal(position);
        if (terminal.is_terminal()) break;
        const std::uint64_t move_seed = derive_move_seed(game_seed, ply);
        five::search::SearchConfig config;
        config.schema_version = 1;
        config.engine_id = engine_id;
        config.seed = move_seed;
        config.threads = options.threads;
        config.max_simulations = options.simulations;
        config.max_candidates = kActionSpace;
        config.engine_options["rollout_policy"] = policy_string;
        five::search::SearchDependencies deps;
        deps.rules = &rules;
        deps.evaluator = nullptr;
        deps.clock = nullptr;
        five::search::NullJobContext ctx;
        auto result = engine->search(position, config, deps, ctx, nullptr);
        if (result.is_err()) {
            throw std::runtime_error("engine search failed at game " + std::to_string(game_index) + " ply " +
                                     std::to_string(ply) + ": " + result.error().message);
        }
        const five::search::SearchResult& search = result.value();
        std::vector<std::pair<std::uint32_t, std::uint64_t>> root_visits;
        for (const auto& candidate : search.candidates) {
            if (candidate.visits == 0) continue;
            if (candidate.move.index >= kActionSpace) {
                throw std::runtime_error("candidate index out of range");
            }
            root_visits.emplace_back(candidate.move.index, candidate.visits);
        }
        std::sort(root_visits.begin(), root_visits.end(),
                  [](const auto& a, const auto& b) { return a.first < b.first; });
        check_root_visits(root_visits);
        std::vector<std::pair<std::uint32_t, std::uint64_t>> candidate_visits = root_visits;
        std::sort(candidate_visits.begin(), candidate_visits.end(), [](const auto& a, const auto& b) {
            if (a.second != b.second) return a.second > b.second;
            return a.first < b.first;
        });
        if (candidate_visits.size() > config.max_candidates) candidate_visits.resize(config.max_candidates);
        check_candidate_visits(candidate_visits, config.max_candidates);
        check_visits_subset(root_visits, candidate_visits);
        std::uint64_t visit_sum = 0;
        for (const auto& [index, count] : root_visits) {
            (void)index;
            visit_sum += count;
        }
        if (root_visits.empty() || visit_sum != search.stats.simulations) {
            throw std::runtime_error("root_visits is not a complete root support: sum=" +
                                     std::to_string(visit_sum) + " simulations=" +
                                     std::to_string(search.stats.simulations));
        }
        if (search.best_move.has_value() &&
            std::find_if(root_visits.begin(), root_visits.end(), [&](const auto& p) {
                return p.first == search.best_move->index;
            }) == root_visits.end()) {
            throw std::runtime_error("best_move is not present in root_visits");
        }
        const std::vector<std::pair<std::uint32_t, double>> policy =
            normalized_policy(root_visits, options.policy_temperature);
        five::core::Move chosen{};
        if (options.move_selection == "argmax") {
            if (!search.best_move.has_value()) throw std::runtime_error("engine returned no best_move");
            chosen = *search.best_move;
        } else {
            // Deterministic sampling from root_visits^(1/T) using the move seed
            // (separate mix state so the choice does not depend on engine RNG).
            std::uint64_t rng = mix64(move_seed ^ 0xA5A5A5A5A5A5A5A5ULL);
            const double u = static_cast<double>(rng >> 11) * (1.0 / 9007199254740992.0);
            double cumulative = 0.0;
            std::uint32_t pick = root_visits.back().first;
            for (const auto& [index, probability] : policy) {
                cumulative += probability;
                if (u <= cumulative) {
                    pick = index;
                    break;
                }
            }
            chosen = five::core::Move{pick};
        }
        auto legal = rules.is_legal(position, chosen);
        if (legal.is_err() || !legal.value()) throw std::runtime_error("generator chose an illegal move");

        SampleData sample;
        sample.ply = ply;
        sample.side = five::core::to_string(position.side_to_move());
        sample.board.reserve(kActionSpace);
        for (std::uint32_t i = 0; i < kActionSpace; ++i) {
            sample.board.push_back(static_cast<int>(position.stone_at(i)));
        }
        if (position.last_move().has_value()) sample.last_move = position.last_move()->index;
        sample.policy = policy;
        sample.root_value = search.root_value.has_value()
                                ? std::optional<double>(static_cast<double>(*search.root_value))
                                : std::nullopt;
        MoveTrace trace;
        trace.root_visits = root_visits;
        trace.candidate_visits = std::move(candidate_visits);
        if (search.root_value.has_value()) trace.root_value = static_cast<double>(*search.root_value);
        trace.simulations = search.stats.simulations;
        trace.elapsed_ms = search.stats.elapsed_ms;

        auto applied = rules.apply(position, chosen);
        if (applied.is_err()) throw std::runtime_error("rules.apply failed: " + applied.error().message);
        position = applied.value();
        moves.push_back(chosen);
        traces.push_back(std::move(trace));
        samples.push_back(std::move(sample));
    }

    const five::core::TerminalState terminal = rules.terminal(position);
    if (!terminal.is_terminal()) throw std::runtime_error("game did not finish within 225 plies");
    std::string winner;
    std::string reason;
    if (terminal.status == five::core::GameStatus::Win && terminal.winner.has_value()) {
        winner = five::core::to_string(*terminal.winner);
        reason = "five";
    } else if (terminal.status == five::core::GameStatus::Draw) {
        winner = "draw";
        reason = "draw_full_board";
    } else {
        throw std::runtime_error("terminal state has no winner/draw");
    }
    for (SampleData& sample : samples) {
        if (winner == "draw") sample.z = 0;
        else sample.z = (sample.side == winner) ? 1 : -1;
    }

    five::core::GameRecord record;
    record.schema_version = five::kGameRecordSchemaVersion;
    record.game_id = options.dataset_id + "-g" + hex16(game_index).substr(9);
    record.dataset_id = options.dataset_id;
    record.game_index = game_index;
    record.seed = game_seed;
    record.spec = five::core::GameSpec::from_rule(rules);
    record.moves = moves;
    record.result.status = "finished";
    record.result.winner = winner;
    record.result.reason = reason;
    record.result.plies = static_cast<std::uint32_t>(moves.size());
    record.final_hash = position.position_hash();
    record.hash_version = record.spec.hash_version;
    record.engine_id = engine_id;
    record.engine_version = engine_version;
    record.evaluator_id.clear();
    record.evaluator_version.clear();
    record.model_id.clear();
    record.model_version.clear();
    record.model_sha256.clear();
    auto replay = five::core::replay_game_record(rules, record);
    if (replay.is_err()) throw std::runtime_error("internal replay_game_record failed: " + replay.error().message);

    Json json = parse_json(record.to_json());
    JsonObject& object = json.as_object();
    object["trace_scope"] = Json("full_root");
    object["trace_contract_version"] = Json("p4a-a1-v1");
    JsonArray& move_array = object["moves"].as_array();
    if (move_array.size() != traces.size()) throw std::runtime_error("move/trace size mismatch");
    for (std::size_t i = 0; i < traces.size(); ++i) {
        JsonObject& entry = move_array[i].as_object();
        check_root_visits(traces[i].root_visits);
        check_candidate_visits(traces[i].candidate_visits, kActionSpace);
        check_visits_subset(traces[i].root_visits, traces[i].candidate_visits);
        entry["root_visits"] = pair_u64_json(traces[i].root_visits);
        entry["visits"] = pair_u64_json(traces[i].candidate_visits);
        entry["trace_scope"] = Json("full_root");
        if (traces[i].root_value.has_value()) entry["root_value"] = Json(*traces[i].root_value);
        entry["simulations"] = Json(traces[i].simulations);
        if (options.emit_timing) entry["elapsed_ms"] = Json(traces[i].elapsed_ms);
    }
    GameOut out;
    out.record = std::move(json);
    out.samples = std::move(samples);
    out.winner = winner;
    return out;
}

std::string make_game_line(const Json& record) { return record.dump(); }

void write_binary_file(const std::filesystem::path& path, const std::string& content) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out) throw std::runtime_error("cannot write " + path.string());
    out.write(content.data(), static_cast<std::streamsize>(content.size()));
    if (!out) throw std::runtime_error("write failed " + path.string());
}

int run(const Options& options) {
    self_test_trace_orders();
    auto rules = make_ruleset();
    auto* engine_registration = five::search::EngineRegistry::builtin().find("classic-mcts");
    if (engine_registration == nullptr || !engine_registration->factory) {
        throw std::runtime_error("classic-mcts engine is not registered");
    }
    std::unique_ptr<five::search::ISearchEngine> engine = engine_registration->factory();
    if (!engine) throw std::runtime_error("engine factory returned null");

    std::vector<GameOut> games;
    games.reserve(options.games);
    for (std::uint32_t local_index = 0; local_index < options.games; ++local_index) {
        const std::uint32_t game_index = options.game_index_offset + local_index;
        games.push_back(generate_game(*rules, options, game_index, engine));
    }

    std::string games_jsonl;
    std::string samples_jsonl;
    std::uint64_t positions = 0;
    std::uint64_t black_wins = 0, white_wins = 0, draws = 0;
    for (const GameOut& game : games) {
        games_jsonl += make_game_line(game.record);
        games_jsonl += '\n';
        if (game.winner == "black") ++black_wins;
        else if (game.winner == "white") ++white_wins;
        else if (game.winner == "draw") ++draws;
    }
    for (std::uint32_t local_index = 0; local_index < games.size(); ++local_index) {
        const std::uint32_t game_index = options.game_index_offset + local_index;
        for (const SampleData& sample : games[local_index].samples) {
            JsonObject s;
            s["schema_version"] = Json("1.0");
            s["dataset_id"] = Json(options.dataset_id);
            s["game_index"] = Json(game_index);
            s["ply"] = Json(sample.ply);
            s["side_to_move"] = Json(sample.side);
            JsonArray board;
            for (const int value : sample.board) board.emplace_back(Json(value));
            s["board"] = Json(std::move(board));
            if (sample.last_move.has_value()) s["last_move"] = Json(*sample.last_move);
            else s["last_move"] = Json(nullptr);
            s["action_space_size"] = Json(kActionSpace);
            s["policy"] = pair_prob_json(sample.policy);
            s["z"] = Json(sample.z);
            if (sample.root_value.has_value()) s["root_value"] = Json(*sample.root_value);
            samples_jsonl += Json(std::move(s)).dump();
            samples_jsonl += '\n';
            ++positions;
        }
    }

    const std::string games_sha = five::core::sha256_hex(games_jsonl);
    const std::string samples_sha = five::core::sha256_hex(samples_jsonl);
    const five::core::RuleInfo info = rules->info();
    const auto* plugin = five::core::RuleRegistry::builtin().find("freestyle-gomoku", 1);
    const std::string symmetry = plugin != nullptr ? plugin->info().capabilities.symmetry_group : "D4";

    JsonObject manifest;
    manifest["schema_version"] = Json("1.0");
    manifest["game_record_schema_version"] = Json(1);
    manifest["dataset_id"] = Json(options.dataset_id);
    manifest["created_at"] = Json(options.created_at);
    manifest["shard"] = Json(JsonObject{{"game_index_offset", Json(options.game_index_offset)},
                                        {"games", Json(static_cast<std::uint64_t>(games.size()))}});
    {
        JsonObject producer;
        producer["name"] = Json("five-train-gen");
        producer["version"] = Json("0.1.0");
#ifdef FIVE_TRAIN_GIT_COMMIT
        producer["git_commit"] = Json(FIVE_TRAIN_GIT_COMMIT);
#else
        producer["git_commit"] = Json("unknown");
#endif
#ifdef FIVE_TRAIN_GIT_DIRTY
        producer["git_dirty"] = Json(FIVE_TRAIN_GIT_DIRTY != 0);
#else
        producer["git_dirty"] = Json(true);
#endif
        producer["device"] = Json("cpu");
        producer["trace_generator"] = Json("five_train_gen");
        manifest["producer"] = Json(std::move(producer));
    }
    {
        JsonObject rules_json;
        rules_json["rule_id"] = Json(info.rule_id);
        rules_json["rule_version"] = Json(info.rule_version);
        rules_json["config_hash"] = Json(info.config_hash);
        rules_json["config_hash_alg"] = Json(info.config_hash_alg);
        rules_json["rule_config"] = parse_json(info.config.canonical_json());
        rules_json["hash_version"] = Json(info.hash_version);
        manifest["rules"] = Json(std::move(rules_json));
    }
    {
        JsonObject encoding;
        encoding["input_encoding_version"] = Json(five::kInputEncodingVersion);
        encoding["action_space_size"] = Json(kActionSpace);
        encoding["symmetry_group"] = Json(symmetry);
        manifest["encoding"] = Json(std::move(encoding));
    }
    {
        JsonObject search;
        search["engine_id"] = Json("classic-mcts");
        search["engine_version"] = Json(engine->capabilities().engine_version);
        search["evaluator_id"] = Json("none");
        search["evaluator_version"] = Json("none");
        JsonObject config;
        config["schema_version"] = Json(1);
        config["engine_id"] = Json("classic-mcts");
        config["max_simulations"] = Json(options.simulations);
        config["max_candidates"] = Json(kActionSpace);
        config["threads"] = Json(options.threads);
        config["engine_options"] = Json(JsonObject{{"rollout_policy", Json(options.rollout_policy)}});
        search["config"] = Json(std::move(config));
        search["seed_derivation"] = Json("splitmix64-v1");
        search["master_seed"] = Json(options.master_seed);
        search["policy_target_temperature"] = Json(options.policy_temperature);
        search["move_selection"] = Json(options.move_selection);
        search["trace_scope"] = Json("full_root");
        search["root_visits_field"] = Json("moves[i].root_visits");
        search["root_visits_semantics"] =
            Json("complete sparse root support (all visits>0 root children, strictly ascending action_index, sum==simulations)");
        search["root_noise"] = Json(JsonObject{{"enabled", Json(false)}});
        manifest["search"] = Json(std::move(search));
    }
    {
        JsonObject counts;
        counts["games"] = Json(static_cast<std::uint64_t>(games.size()));
        counts["positions"] = Json(positions);
        counts["black_wins"] = Json(black_wins);
        counts["white_wins"] = Json(white_wins);
        counts["draws"] = Json(draws);
        counts["unfinished"] = Json(0);
        manifest["counts"] = Json(std::move(counts));
    }
    {
        JsonArray shards;
        JsonObject games_shard;
        games_shard["path"] = Json("games.jsonl");
        games_shard["sha256"] = Json(games_sha);
        games_shard["bytes"] = Json(static_cast<std::uint64_t>(games_jsonl.size()));
        games_shard["kind"] = Json("games");
        games_shard["format"] = Json("jsonl-v1");
        shards.emplace_back(Json(std::move(games_shard)));
        JsonObject samples_shard;
        samples_shard["path"] = Json("samples.jsonl");
        samples_shard["sha256"] = Json(samples_sha);
        samples_shard["bytes"] = Json(static_cast<std::uint64_t>(samples_jsonl.size()));
        samples_shard["kind"] = Json("samples");
        samples_shard["format"] = Json("jsonl-v1");
        shards.emplace_back(Json(std::move(samples_shard)));
        manifest["shards"] = Json(std::move(shards));
    }
    manifest["splits"] = Json(JsonObject{{"validation_game_indices", Json(JsonArray{})}});
    manifest["license"] = Json("internal-research");
    manifest["notes"] = Json(
        "P4A A1 offline teacher dataset from C++ RuleSet + ClassicMctsEngine (tactical rollout default). "
        "Every move (both sides) has full root_visits ordered by action_index; the P2 candidate field visits keeps "
        "visits-desc/action_index-asc order, root_value/simulations are preserved, elapsed_ms is omitted unless "
        "--emit-timing. Replay is verified with core::replay_game_record.");
    {
        // Exactly the seven fixed keys of the AI v0.4 trace_contract (all
        // const in dataset-manifest.schema.json; additional keys are allowed
        // by the schema, but the frozen contract is these seven declarations).
        JsonObject trace;
        trace["training_scope"] = Json("full_root");
        trace["root_visits_field"] = Json("root_visits");
        trace["trace_scope_field"] = Json("trace_scope");
        trace["root_visits_order"] = Json("action_index_ascending");
        trace["p2_candidate_field"] = Json("visits");
        trace["p2_candidate_order"] = Json("visits_desc_action_index_asc");
        trace["per_move_field"] = Json("moves[i]");
        manifest["trace_contract"] = Json(std::move(trace));
    }

    const std::filesystem::path out_dir(options.out_dir);
    std::filesystem::create_directories(out_dir);
    write_binary_file(out_dir / "games.jsonl", games_jsonl);
    write_binary_file(out_dir / "samples.jsonl", samples_jsonl);
    const std::string manifest_text = Json(std::move(manifest)).dump() + "\n";
    write_binary_file(out_dir / "manifest.json", manifest_text);
    const std::string manifest_sha = five::core::sha256_hex(manifest_text);
    const std::string sums =
        games_sha + "  games.jsonl\n" + manifest_sha + "  manifest.json\n" + samples_sha + "  samples.jsonl\n";
    write_binary_file(out_dir / "SHA256SUMS.txt", sums);

    JsonObject summary;
    summary["dataset_dir"] = Json(std::filesystem::absolute(out_dir).string());
    summary["dataset_id"] = Json(options.dataset_id);
    summary["games"] = Json(static_cast<std::uint64_t>(games.size()));
    summary["positions"] = Json(positions);
    summary["black_wins"] = Json(black_wins);
    summary["white_wins"] = Json(white_wins);
    summary["draws"] = Json(draws);
    summary["games_sha256"] = Json(games_sha);
    summary["games_bytes"] = Json(static_cast<std::uint64_t>(games_jsonl.size()));
    summary["samples_sha256"] = Json(samples_sha);
    summary["samples_bytes"] = Json(static_cast<std::uint64_t>(samples_jsonl.size()));
    summary["manifest_sha256"] = Json(manifest_sha);
    summary["manifest_bytes"] = Json(static_cast<std::uint64_t>(manifest_text.size()));
    summary["game_index_offset"] = Json(options.game_index_offset);
    summary["trace_scope"] = Json("full_root");
    summary["self_check"] = Json("PASS");
    std::printf("%s\n", Json(std::move(summary)).dump().c_str());
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    try {
        const Options options = parse_args(argc, argv);
        return run(options);
    } catch (const std::exception& e) {
        std::fprintf(stderr, "five_train_gen: %s\n", e.what());
        usage();
        return 2;
    }
}
