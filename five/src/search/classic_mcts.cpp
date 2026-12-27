#include "five/search/classic_mcts.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <limits>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <variant>
#include <vector>

#include "five/version.hpp"

namespace five::search {
namespace {

using Clock = IClock;
constexpr double kExploration = 1.4142135623730951;  // sqrt(2), UCB1 constant
constexpr std::uint32_t kProgressIntervalMs = 100;
constexpr std::uint32_t kTacticalSelectionDepth = 8;

inline std::uint64_t splitmix64(std::uint64_t& state) noexcept {
    std::uint64_t z = (state += 0x9E3779B97F4A7C15ULL);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
    return z ^ (z >> 31);
}

struct Rng {
    std::uint64_t state;
    explicit Rng(std::uint64_t seed) noexcept : state(seed) {}
    std::uint64_t next() noexcept { return splitmix64(state); }
};

inline std::uint64_t splitmix64_state(std::uint64_t seed, std::uint32_t worker_index) noexcept {
    std::uint64_t state = seed ^ (0x9E3779B97F4A7C15ULL * static_cast<std::uint64_t>(worker_index + 1));
    return splitmix64(state);
}

struct Node {
    core::Position position;
    core::Move move{};
    core::Player mover = core::Player::Black;
    std::uint32_t parent = 0;
    std::uint32_t depth = 0;
    std::uint32_t legal_count = 0;
    std::vector<std::uint32_t> children;
    std::uint64_t visits = 0;
    double value_sum = 0.0;
};

struct RootChildStat {
    core::Move move{};
    std::uint64_t visits = 0;
    double value_sum = 0.0;
};

struct WorkerOutcome {
    std::uint64_t simulations = 0;
    std::uint64_t nodes = 1;
    std::uint32_t max_depth = 0;
    bool hit_depth = false;
    bool hit_cancel = false;
    bool hit_deadline = false;
    bool hit_time_limit = false;
    std::uint64_t root_visits = 0;
    std::vector<RootChildStat> root_children;
};

struct RolloutResult {
    bool aborted = false;
    std::optional<core::Player> winner;
};

std::uint64_t elapsed_ms(Clock& clock, IClock::TimePoint start) noexcept {
    const auto now = clock.now();
    if (now <= start) return 0;
    return static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(now - start).count());
}

// Local-density heuristic used only inside the first rollout_depth plies of a
// tactical rollout (never consults rule-specific win patterns; it only reads
// stone occupancy from Position and the RuleSet legal move list).
core::Move weighted_pick(const core::Position& position, const std::vector<core::Move>& legal, Rng& rng) {
    const core::BoardGeometry& geometry = position.geometry();
    const int n = static_cast<int>(geometry.board_size());
    const int center = (n - 1) / 2;
    std::vector<std::uint32_t> weights;
    weights.reserve(legal.size());
    std::uint64_t total = 0;
    for (const core::Move& move : legal) {
        const int x = static_cast<int>(geometry.x_of(move.index));
        const int y = static_cast<int>(geometry.y_of(move.index));
        std::uint32_t weight = 1;
        for (int dy = -2; dy <= 2; ++dy) {
            for (int dx = -2; dx <= 2; ++dx) {
                if (dx == 0 && dy == 0) continue;
                const int nx = x + dx;
                const int ny = y + dy;
                if (nx < 0 || ny < 0 || nx >= n || ny >= n) continue;
                if (position.stone_at_xy(static_cast<std::uint32_t>(nx), static_cast<std::uint32_t>(ny)) !=
                    core::Stone::Empty) {
                    const bool near = dx >= -1 && dx <= 1 && dy >= -1 && dy <= 1;
                    weight += near ? 4u : 1u;
                }
            }
        }
        const int distance = std::abs(x - center) + std::abs(y - center);
        if (distance < 7) weight += static_cast<std::uint32_t>((7 - distance) / 2);
        weights.push_back(weight);
        total += weight;
    }
    if (total == 0) return legal.back();
    std::uint64_t pick = rng.next() % total;
    for (std::size_t i = 0; i < legal.size(); ++i) {
        if (pick < weights[i]) return legal[i];
        pick -= weights[i];
    }
    return legal.back();
}

RolloutResult rollout_random(const core::RuleSet& rules, core::Position position, Rng& rng,
                             const JobContext& ctx, Clock& clock, IClock::TimePoint start,
                             bool has_deadline, IClock::TimePoint deadline, bool tactical,
                             std::uint32_t rollout_depth) {
    RolloutResult result;
    core::TerminalState terminal = rules.terminal(position);
    std::uint32_t plies = 0;
    while (!terminal.is_terminal()) {
        if ((plies & 15u) == 0) {
            if (ctx.cancelled()) {
                result.aborted = true;
                return result;
            }
            if (has_deadline && clock.now() >= deadline) {
                result.aborted = true;
                return result;
            }
        }
        auto legal = rules.legal_moves(position);
        if (legal.is_err() || legal.value().empty()) break;
        core::Move move = legal.value()[rng.next() % legal.value().size()];
        if (tactical && plies < rollout_depth) {
            const core::Player mover = position.side_to_move();
            const core::Player opponent =
                mover == core::Player::Black ? core::Player::White : core::Player::Black;
            const std::vector<core::Move> own_wins = rules.winning_moves(position, mover);
            if (!own_wins.empty()) {
                const core::Move candidate = own_wins[rng.next() % own_wins.size()];
                if (position.stone_at(candidate.index) == core::Stone::Empty) move = candidate;
            } else {
                const std::vector<core::Move> opponent_wins = rules.winning_moves(position, opponent);
                if (!opponent_wins.empty()) {
                    const core::Move candidate = opponent_wins[rng.next() % opponent_wins.size()];
                    if (position.stone_at(candidate.index) == core::Stone::Empty) move = candidate;
                } else {
                    move = weighted_pick(position, legal.value(), rng);
                }
            }
        }
        auto next = rules.apply(position, move);
        if (next.is_err()) break;
        position = next.value();
        ++plies;
        terminal = rules.terminal(position);
    }
    if (terminal.status == core::GameStatus::Win && terminal.winner.has_value()) {
        result.winner = terminal.winner;
    }
    return result;
}

struct ProgressCallback {
    IProgressSink* sink = nullptr;
    std::string engine_id;
    std::string engine_version;
    Clock* clock = nullptr;
    IClock::TimePoint start{};
    std::uint32_t threads_effective = 1;
    std::uint64_t seed_used = 0;
    std::uint32_t max_candidates = 8;
    IClock::TimePoint last_emit{};
    bool emitted = false;
    std::uint32_t root_legal_count = 0;
    double root_prior = 0.0;

    void maybe_emit(const std::vector<Node>& nodes, std::uint64_t simulations, std::uint32_t max_depth,
                    std::uint64_t total_nodes, bool force) {
        if (sink == nullptr) return;
        const auto now = clock->now();
        if (!force && now - last_emit < std::chrono::milliseconds(kProgressIntervalMs)) return;
        last_emit = now;
        emitted = true;
        SearchProgress progress;
        progress.engine_id = engine_id;
        progress.engine_version = engine_version;
        progress.stats.elapsed_ms = elapsed_ms(*clock, start);
        progress.stats.simulations = simulations;
        progress.stats.nodes = std::max<std::uint64_t>(1, total_nodes);
        progress.stats.depth = max_depth;
        progress.stats.nps = progress.stats.elapsed_ms > 0
                                 ? static_cast<double>(simulations) * 1000.0 /
                                       static_cast<double>(progress.stats.elapsed_ms)
                                 : 0.0;
        progress.stats.threads_effective = threads_effective;
        progress.stats.seed_used = seed_used;
        if (!nodes.empty()) {
            std::vector<RootChildStat> stats;
            for (const std::uint32_t ci : nodes[0].children) {
                const Node& child = nodes[ci];
                if (child.visits > 0) stats.push_back(RootChildStat{child.move, child.visits, child.value_sum});
            }
            std::sort(stats.begin(), stats.end(), [](const RootChildStat& a, const RootChildStat& b) {
                if (a.visits != b.visits) return a.visits > b.visits;
                return a.move.index < b.move.index;
            });
            const std::uint64_t root_visits = std::max<std::uint64_t>(1, nodes[0].visits);
            const double log_n = std::log(static_cast<double>(root_visits));
            const std::size_t count = std::min<std::size_t>(stats.size(), max_candidates);
            for (std::size_t i = 0; i < count; ++i) {
                MoveStat stat;
                stat.move = stats[i].move;
                stat.visits = stats[i].visits;
                stat.q = static_cast<float>(stats[i].value_sum / static_cast<double>(stats[i].visits));
                stat.prior = static_cast<float>(root_prior);
                stat.score = static_cast<float>(stats[i].value_sum / static_cast<double>(stats[i].visits) +
                                                std::sqrt(2.0 * log_n / static_cast<double>(stats[i].visits)));
                progress.candidates.push_back(stat);
            }
            if (!progress.candidates.empty()) progress.best_move = progress.candidates.front().move;
        }
        try {
            sink->on_progress(progress);
        } catch (...) {
            // Progress sink failures never break the search.
        }
    }
};

// Multi-worker progress: each worker publishes its latest root statistics under
// one mutex; at most one callback is emitted per throttle interval, aggregated
// over all workers (root counted once). Calls are serialized with the mutex and
// sealed after join so no progress callback can fire after search() returns.
struct SharedProgressState {
    struct Snapshot {
        std::uint64_t simulations = 0;
        std::uint64_t nodes = 1;
        std::uint32_t max_depth = 0;
        std::vector<RootChildStat> root_children;
    };

    ProgressCallback base;
    std::uint32_t workers = 1;
    std::mutex mutex;
    IClock::TimePoint last_emit{};
    bool emitted = false;
    bool sealed = false;
    std::vector<Snapshot> snapshots;

    SharedProgressState(const ProgressCallback& base_in, std::uint32_t workers_in)
        : base(base_in), workers(workers_in), last_emit(base_in.start), snapshots(workers_in) {}

    void report(std::uint32_t worker_index, const std::vector<Node>& nodes, std::uint64_t simulations,
                std::uint32_t max_depth) {
        std::lock_guard<std::mutex> lock(mutex);
        if (sealed || worker_index >= snapshots.size()) return;
        Snapshot& snapshot = snapshots[worker_index];
        snapshot.simulations = simulations;
        snapshot.nodes = nodes.size();
        snapshot.max_depth = max_depth;
        snapshot.root_children.clear();
        if (!nodes.empty()) {
            for (const std::uint32_t ci : nodes[0].children) {
                const Node& child = nodes[ci];
                if (child.visits > 0) {
                    snapshot.root_children.push_back(RootChildStat{child.move, child.visits, child.value_sum});
                }
            }
        }
        const auto now = base.clock->now();
        if (now - last_emit < std::chrono::milliseconds(kProgressIntervalMs)) return;
        last_emit = now;
        emitted = true;

        std::uint64_t total_simulations = 0;
        std::uint64_t total_nodes = 1;
        std::uint32_t total_depth = 0;
        std::vector<RootChildStat> merged;
        for (const Snapshot& snap : snapshots) {
            total_simulations += snap.simulations;
            total_nodes += snap.nodes > 0 ? snap.nodes - 1 : 0;
            total_depth = std::max(total_depth, snap.max_depth);
            merged.insert(merged.end(), snap.root_children.begin(), snap.root_children.end());
        }
        std::sort(merged.begin(), merged.end(),
                  [](const RootChildStat& a, const RootChildStat& b) { return a.move.index < b.move.index; });
        std::vector<RootChildStat> aggregated;
        for (const RootChildStat& stat : merged) {
            if (!aggregated.empty() && aggregated.back().move.index == stat.move.index) {
                aggregated.back().visits += stat.visits;
                aggregated.back().value_sum += stat.value_sum;
            } else {
                aggregated.push_back(stat);
            }
        }
        std::sort(aggregated.begin(), aggregated.end(), [](const RootChildStat& a, const RootChildStat& b) {
            if (a.visits != b.visits) return a.visits > b.visits;
            return a.move.index < b.move.index;
        });

        SearchProgress progress;
        progress.engine_id = base.engine_id;
        progress.engine_version = base.engine_version;
        progress.stats.elapsed_ms = elapsed_ms(*base.clock, base.start);
        progress.stats.simulations = total_simulations;
        progress.stats.nodes = std::max<std::uint64_t>(1, total_nodes);
        progress.stats.depth = total_depth;
        progress.stats.nps = progress.stats.elapsed_ms > 0
                                 ? static_cast<double>(total_simulations) * 1000.0 /
                                       static_cast<double>(progress.stats.elapsed_ms)
                                 : 0.0;
        progress.stats.threads_effective = workers;
        progress.stats.seed_used = base.seed_used;
        const std::uint64_t root_visits = std::max<std::uint64_t>(1, total_simulations);
        const double log_n = std::log(static_cast<double>(root_visits));
        const std::size_t count = std::min<std::size_t>(aggregated.size(), base.max_candidates);
        for (std::size_t i = 0; i < count; ++i) {
            MoveStat stat;
            stat.move = aggregated[i].move;
            stat.visits = aggregated[i].visits;
            const double q = static_cast<double>(aggregated[i].value_sum) /
                             static_cast<double>(std::max<std::uint64_t>(1, aggregated[i].visits));
            stat.q = static_cast<float>(q);
            stat.prior = static_cast<float>(base.root_prior);
            stat.score = static_cast<float>(q + std::sqrt(2.0 * log_n /
                                                          static_cast<double>(std::max<std::uint64_t>(1, aggregated[i].visits))));
            progress.candidates.push_back(stat);
        }
        if (!progress.candidates.empty()) progress.best_move = progress.candidates.front().move;
        try {
            base.sink->on_progress(progress);
        } catch (...) {
            // Progress sink failures never break the search.
        }
    }

    void seal() {
        std::lock_guard<std::mutex> lock(mutex);
        sealed = true;
    }
};

}  // namespace

EngineCapabilities ClassicMctsEngine::capabilities() const {
    EngineCapabilities caps;
    caps.engine_id = "classic-mcts";
    caps.engine_version = "1.0.0";
    caps.api_version = five::kSearchApiVersion;
    caps.depth_semantics = "upper_bound";
    caps.uses_evaluator = false;
    caps.requires_value = false;
    caps.requires_policy = false;
    caps.supports_cancel = true;
    caps.supports_deadline = true;
    caps.supports_progress = true;
    caps.max_simulations_overshoot_bound = 0;
    caps.selection_policy = "visits_desc_action_index_asc; fallback_min_action_index";
    caps.option_schema.clear();
    {
        EngineOptionSchema policy;
        policy.name = "rollout_policy";
        policy.type = "string";
        policy.description =
            "tactical (default): RuleSet-driven immediate-win / block priority plus local-density weighted "
            "random for the first rollout_depth plies; uniform: pure uniform random rollouts (comparison only)";
        policy.default_value = "tactical";
        caps.option_schema.push_back(policy);
        EngineOptionSchema depth;
        depth.name = "rollout_depth";
        depth.type = "integer";
        depth.description = "number of initial rollout plies using the tactical policy (0..64, default 8)";
        depth.default_value = "8";
        caps.option_schema.push_back(depth);
    }
    caps.threads_supported = true;
    caps.determinism_profile =
        "threads=1;simulation_budget;deterministic_rollouts;rollout_policy=tactical(default)|uniform(option)";
    return caps;
}

std::unique_ptr<ISearchEngine> make_classic_mcts_engine() {
    return std::unique_ptr<ISearchEngine>(new ClassicMctsEngine());
}

Result<SearchResult, SearchError> ClassicMctsEngine::search(
    const core::Position& root, const SearchConfig& config, const SearchDependencies& deps,
    JobContext& ctx, IProgressSink* sink) {
    try {
        static SystemClock fallback_clock;
        IClock& clock = deps.clock != nullptr ? *deps.clock : static_cast<IClock&>(fallback_clock);
        const IClock::TimePoint start = clock.now();
        const EngineCapabilities caps = capabilities();

        auto fail = [](const char* code, std::string message) {
            return Result<SearchResult, SearchError>::err(SearchError{code, std::move(message), false});
        };
        if (deps.rules == nullptr) return fail(search_error_code::kInvalidPosition, "SearchDependencies::rules is null");
        if (const auto invalid = validate_search_config(config)) {
            return Result<SearchResult, SearchError>::err(*invalid);
        }
        if (!config.engine_id.empty() && config.engine_id != caps.engine_id) {
            return fail(search_error_code::kEngineNotFound,
                        "classic-mcts cannot serve engine_id \"" + config.engine_id + "\"");
        }
        bool tactical_rollout = true;
        std::uint32_t rollout_depth = 8;
        for (const auto& entry : config.engine_options) {
            if (entry.first == "rollout_policy") {
                const auto* value = std::get_if<std::string>(&entry.second);
                if (value == nullptr || (*value != "tactical" && *value != "uniform")) {
                    return fail(search_error_code::kInvalidConfig,
                                "engine_options.rollout_policy must be \"tactical\" or \"uniform\"");
                }
                tactical_rollout = (*value == "tactical");
            } else if (entry.first == "rollout_depth") {
                std::uint64_t parsed = 0;
                if (const auto* u = std::get_if<std::uint64_t>(&entry.second)) parsed = *u;
                else if (const auto* i = std::get_if<std::int64_t>(&entry.second)) {
                    if (*i < 0) {
                        return fail(search_error_code::kInvalidConfig,
                                    "engine_options.rollout_depth must be an integer in [0, 64]");
                    }
                    parsed = static_cast<std::uint64_t>(*i);
                } else {
                    return fail(search_error_code::kInvalidConfig,
                                "engine_options.rollout_depth must be an integer in [0, 64]");
                }
                if (parsed > 64) {
                    return fail(search_error_code::kInvalidConfig,
                                "engine_options.rollout_depth must be an integer in [0, 64]");
                }
                rollout_depth = static_cast<std::uint32_t>(parsed);
            } else {
                return fail(search_error_code::kInvalidConfig,
                            "unknown engine option: " + entry.first);
            }
        }
        const core::RuleSet& rules = *deps.rules;
        if (root.geometry() != rules.geometry()) {
            return fail(search_error_code::kInvalidPosition, "root geometry does not match RuleSet geometry");
        }
        auto root_legal_result = rules.legal_moves(root);
        if (root_legal_result.is_err()) {
            return fail(search_error_code::kInvalidPosition, root_legal_result.error().message);
        }
        const std::vector<core::Move>& root_legal = root_legal_result.value();

        SearchResult result;
        result.engine_id = caps.engine_id;
        result.engine_version = caps.engine_version;
        // ClassicMctsEngine declares uses_evaluator=false and never calls an
        // injected evaluator; it therefore does not echo evaluator identity
        // (avoid misleading "used evaluator" metadata).
        result.stats.seed_used = config.seed.has_value()
                                     ? *config.seed
                                     : (static_cast<std::uint64_t>(start.time_since_epoch().count()) ^ 0xC1A551C0ULL);

        auto finalize_elapsed = [&]() {
            result.stats.elapsed_ms = elapsed_ms(clock, start);
            result.stats.nps = result.stats.elapsed_ms > 0
                                   ? static_cast<double>(result.stats.simulations) * 1000.0 /
                                         static_cast<double>(result.stats.elapsed_ms)
                                   : 0.0;
        };
        if (root_legal.empty()) {
            result.best_move = std::nullopt;
            result.stop_reason = StopReason::Terminal;
            result.stats.simulations = 0;
            result.stats.nodes = 1;
            result.stats.depth = 0;
            result.stats.threads_effective = 1;
            finalize_elapsed();
            return Result<SearchResult, SearchError>::ok(std::move(result));
        }

        const IClock::TimePoint search_start = start;
        const bool has_deadline = ctx.deadline().has_value();
        const IClock::TimePoint deadline = has_deadline ? *ctx.deadline() : IClock::TimePoint{};
        const bool has_max_depth = config.max_depth.has_value();
        const std::uint32_t max_depth = has_max_depth ? *config.max_depth : 0;
        const bool has_time_limit = config.time_limit_ms.has_value();
        const std::uint64_t time_limit = has_time_limit ? *config.time_limit_ms : 0;
        const bool has_sim_budget = config.max_simulations.has_value();
        const std::uint64_t sim_budget = has_sim_budget ? *config.max_simulations : 0;
        const std::uint64_t seed_used = result.stats.seed_used;
        const std::uint32_t max_candidates = config.max_candidates;
        const double root_prior = 1.0 / static_cast<double>(root_legal.size());

        // Root urgency prior (tactical policy): a move that creates at least
        // two immediate winning points for the mover is an open four / double
        // threat and is prioritised at the root. Win detection stays in the
        // RuleSet (winning_moves); this only enumerates legal root moves.
        std::vector<core::Move> urgent_root_moves;
        if (tactical_rollout) {
            const core::Player mover = root.side_to_move();
            for (const core::Move& move : root_legal) {
                auto next = rules.apply(root, move);
                if (next.is_err()) continue;
                const std::vector<core::Move> wins = rules.winning_moves(next.value(), mover);
                if (wins.size() >= 2) urgent_root_moves.push_back(move);
            }
        }

        // Bounded worker count: threads is an upper bound, capped by hardware.
        std::uint32_t workers = std::max<std::uint32_t>(1, std::min<std::uint32_t>(
            config.threads, std::max<std::uint32_t>(1, std::thread::hardware_concurrency())));
        if (has_sim_budget) {
            workers = static_cast<std::uint32_t>(
                std::max<std::uint64_t>(1, std::min<std::uint64_t>(workers, sim_budget)));
        }

        const bool emit_progress = sink != nullptr;
        ProgressCallback progress;
        progress.sink = sink;
        progress.engine_id = caps.engine_id;
        progress.engine_version = caps.engine_version;
        progress.clock = &clock;
        progress.start = start;
        progress.threads_effective = workers;
        progress.seed_used = seed_used;
        progress.max_candidates = max_candidates;
        progress.last_emit = start;
        progress.emitted = false;
        progress.root_legal_count = static_cast<std::uint32_t>(root_legal.size());
        progress.root_prior = root_prior;

        auto run_one = [&](std::uint32_t worker_index, std::uint64_t quota, ProgressCallback* live_progress,
                           SharedProgressState* shared_progress) {
            WorkerOutcome out;
            Rng rng(splitmix64_state(seed_used, worker_index));
            std::vector<Node> nodes;
            nodes.reserve(2048);
            Node root_node;
            root_node.position = root;
            root_node.move = core::Move{};
            root_node.mover = root.side_to_move();
            root_node.parent = 0;
            root_node.depth = 0;
            root_node.legal_count = static_cast<std::uint32_t>(root_legal.size());
            nodes.push_back(std::move(root_node));
            out.max_depth = 0;
            out.hit_depth = false;
            out.hit_cancel = false;
            out.hit_deadline = false;
            out.hit_time_limit = false;

            for (;;) {
                if (out.simulations >= quota) break;
                if (ctx.cancelled()) {
                    out.hit_cancel = true;
                    break;
                }
                if (has_deadline && clock.now() >= deadline) {
                    out.hit_deadline = true;
                    break;
                }
                if (has_time_limit && elapsed_ms(clock, search_start) >= time_limit) {
                    out.hit_time_limit = true;
                    break;
                }
                if (has_max_depth && out.max_depth >= max_depth) {
                    out.hit_depth = true;
                    break;
                }

                // Selection + expansion (one node per simulation).
                std::uint32_t current = 0;
                std::uint32_t leaf = 0;
                for (;;) {
                    Node& node = nodes[current];
                    if (node.legal_count == 0) {
                        leaf = current;  // terminal node: rollout is immediate
                        break;
                    }
                    if (has_max_depth && node.depth >= max_depth) {
                        leaf = current;  // depth ceiling: rollout from here, never create deeper nodes
                        break;
                    }
                    // Tactical urgency at shallow nodes (and root urgency prior):
                    // 1) immediate win for mover, 2) block opponent's immediate win,
                    // 3) root move creating >=2 immediate winning points (open four).
                    if (tactical_rollout && node.depth < kTacticalSelectionDepth) {
                        const core::Player mover = node.position.side_to_move();
                        const core::Player opponent =
                            mover == core::Player::Black ? core::Player::White : core::Player::Black;
                        core::Move forced{};
                        bool has_forced = false;
                        std::vector<core::Move> own_wins = rules.winning_moves(node.position, mover);
                        if (!own_wins.empty()) {
                            forced = own_wins.front();
                            has_forced = true;
                        } else {
                            std::vector<core::Move> opponent_wins = rules.winning_moves(node.position, opponent);
                            if (!opponent_wins.empty()) {
                                forced = opponent_wins.front();
                                has_forced = true;
                            } else if (current == 0 && !urgent_root_moves.empty()) {
                                forced = urgent_root_moves[rng.next() % urgent_root_moves.size()];
                                has_forced = true;
                            }
                        }
                        if (has_forced) {
                            std::uint32_t existing = std::numeric_limits<std::uint32_t>::max();
                            for (const std::uint32_t ci : node.children) {
                                if (nodes[ci].move.index == forced.index) {
                                    existing = ci;
                                    break;
                                }
                            }
                            if (existing != std::numeric_limits<std::uint32_t>::max()) {
                                current = existing;
                                continue;
                            }
                            auto next = rules.apply(node.position, forced);
                            if (next.is_err()) {
                                leaf = current;
                                break;
                            }
                            Node child;
                            child.position = next.value();
                            child.move = forced;
                            child.mover = mover;
                            child.parent = current;
                            child.depth = node.depth + 1;
                            auto child_legal = rules.legal_moves(child.position);
                            child.legal_count = child_legal.is_ok()
                                                    ? static_cast<std::uint32_t>(child_legal.value().size())
                                                    : 0u;
                            const std::uint32_t child_index = static_cast<std::uint32_t>(nodes.size());
                            nodes.push_back(std::move(child));
                            nodes[current].children.push_back(child_index);
                            if (nodes[child_index].depth > out.max_depth) out.max_depth = nodes[child_index].depth;
                            leaf = child_index;
                            break;
                        }
                    }
                    if (node.children.size() < node.legal_count) {
                        auto legal = rules.legal_moves(node.position);
                        if (legal.is_err() || legal.value().empty()) {
                            leaf = current;
                            break;
                        }
                        const core::Move move = legal.value()[node.children.size()];
                        auto next = rules.apply(node.position, move);
                        if (next.is_err()) {
                            leaf = current;
                            break;
                        }
                        Node child;
                        child.position = next.value();
                        child.move = move;
                        child.mover = node.position.side_to_move();
                        child.parent = current;
                        child.depth = node.depth + 1;
                        auto child_legal = rules.legal_moves(child.position);
                        child.legal_count =
                            child_legal.is_ok() ? static_cast<std::uint32_t>(child_legal.value().size()) : 0u;
                        const std::uint32_t child_index = static_cast<std::uint32_t>(nodes.size());
                        nodes.push_back(std::move(child));
                        nodes[current].children.push_back(child_index);
                        leaf = child_index;
                        if (nodes[child_index].depth > out.max_depth) out.max_depth = nodes[child_index].depth;
                        break;
                    }
                    // Fully expanded: UCT selection with deterministic tie-break on move index.
                    const double log_n = std::log(static_cast<double>(std::max<std::uint64_t>(1, node.visits)));
                    std::uint32_t best = std::numeric_limits<std::uint32_t>::max();
                    double best_score = -std::numeric_limits<double>::infinity();
                    core::Move best_move{};
                    for (const std::uint32_t ci : node.children) {
                        const Node& child = nodes[ci];
                        const double q = child.visits > 0
                                             ? child.value_sum / static_cast<double>(child.visits)
                                             : 0.0;
                        const double u = kExploration * std::sqrt(log_n / static_cast<double>(
                                                                                 std::max<std::uint64_t>(1, child.visits)));
                        const double score = q + u;
                        if (best == std::numeric_limits<std::uint32_t>::max() || score > best_score ||
                            (score == best_score && child.move.index < best_move.index)) {
                            best = ci;
                            best_score = score;
                            best_move = child.move;
                        }
                    }
                    if (best == std::numeric_limits<std::uint32_t>::max()) {
                        leaf = current;
                        break;
                    }
                    current = best;
                }

                // Rollout from the leaf.
                const RolloutResult rollout = rollout_random(rules, nodes[leaf].position, rng, ctx, clock,
                                                             search_start, has_deadline, deadline,
                                                             tactical_rollout, rollout_depth);
                if (rollout.aborted) {
                    if (ctx.cancelled()) out.hit_cancel = true;
                    else out.hit_deadline = true;
                    break;
                }

                // Backpropagation: node value is from the perspective of the mover into that node.
                std::uint32_t idx = leaf;
                for (;;) {
                    Node& node = nodes[idx];
                    ++node.visits;
                    if (node.depth > 0) {
                        if (rollout.winner.has_value()) {
                            node.value_sum += (*rollout.winner == node.mover) ? 1.0 : -1.0;
                        }
                    }
                    if (idx == 0) break;
                    idx = node.parent;
                }
                ++out.simulations;
                if (has_max_depth && out.max_depth >= max_depth) {
                    out.hit_depth = true;
                }
                if (live_progress != nullptr) {
                    std::uint64_t total_nodes = 1 + (nodes.size() - 1);
                    live_progress->maybe_emit(nodes, out.simulations, out.max_depth, total_nodes, false);
                } else if (shared_progress != nullptr) {
                    shared_progress->report(worker_index, nodes, out.simulations, out.max_depth);
                }
                if (out.hit_depth) break;
            }

            out.nodes = nodes.size();
            out.root_visits = nodes[0].visits;
            for (const std::uint32_t ci : nodes[0].children) {
                const Node& child = nodes[ci];
                if (child.visits > 0) {
                    out.root_children.push_back(RootChildStat{child.move, child.visits, child.value_sum});
                }
            }
            return out;
        };

        // Partition the simulation budget deterministically across workers.
        std::vector<std::uint64_t> quotas(workers, 0);
        if (has_sim_budget) {
            const std::uint64_t base = sim_budget / workers;
            const std::uint64_t rem = sim_budget % workers;
            for (std::uint32_t i = 0; i < workers; ++i) quotas[i] = base + (i < rem ? 1 : 0);
        } else {
            for (std::uint32_t i = 0; i < workers; ++i) quotas[i] = std::numeric_limits<std::uint64_t>::max();
        }

        std::vector<WorkerOutcome> outcomes(workers);
        const bool single = workers == 1;
        if (single) {
            outcomes[0] = run_one(0, quotas[0], emit_progress ? &progress : nullptr, nullptr);
        } else {
            std::unique_ptr<SharedProgressState> shared_progress;
            if (emit_progress) shared_progress = std::make_unique<SharedProgressState>(progress, workers);
            std::vector<std::thread> threads;
            threads.reserve(workers);
            std::atomic<bool> worker_failed{false};
            for (std::uint32_t i = 0; i < workers; ++i) {
                threads.emplace_back([&, i] {
                    try {
                        outcomes[i] = run_one(i, quotas[i], nullptr, shared_progress.get());
                    } catch (...) {
                        outcomes[i] = WorkerOutcome{};
                        worker_failed.store(true, std::memory_order_relaxed);
                    }
                });
            }
            for (auto& thread : threads) thread.join();
            if (shared_progress) {
                progress.emitted = shared_progress->emitted;
                shared_progress->seal();
            }
            if (worker_failed.load(std::memory_order_relaxed)) {
                return fail(search_error_code::kInternal, "classic-mcts worker thread exception");
            }
        }

        // Merge worker results.
        std::uint64_t simulations = 0;
        std::uint64_t nodes_total = 1;
        std::uint32_t max_depth_reached = 0;
        std::uint64_t root_visits = 0;
        bool any_cancel = false, any_deadline = false, any_time = false, any_depth = false;
        std::vector<RootChildStat> merged;
        for (const WorkerOutcome& outcome : outcomes) {
            simulations += outcome.simulations;
            nodes_total += outcome.nodes > 0 ? outcome.nodes - 1 : 0;
            max_depth_reached = std::max(max_depth_reached, outcome.max_depth);
            root_visits += outcome.root_visits;
            any_cancel = any_cancel || outcome.hit_cancel;
            any_deadline = any_deadline || outcome.hit_deadline;
            any_time = any_time || outcome.hit_time_limit;
            any_depth = any_depth || outcome.hit_depth;
            merged.insert(merged.end(), outcome.root_children.begin(), outcome.root_children.end());
        }
        // Aggregate by move index (workers share the same root move space).
        std::sort(merged.begin(), merged.end(),
                  [](const RootChildStat& a, const RootChildStat& b) { return a.move.index < b.move.index; });
        std::vector<RootChildStat> aggregated;
        for (const RootChildStat& stat : merged) {
            if (!aggregated.empty() && aggregated.back().move.index == stat.move.index) {
                aggregated.back().visits += stat.visits;
                aggregated.back().value_sum += stat.value_sum;
            } else {
                aggregated.push_back(stat);
            }
        }

        result.stats.simulations = simulations;
        result.stats.nodes = std::max<std::uint64_t>(1, nodes_total);
        result.stats.depth = max_depth_reached;
        result.stats.threads_effective = workers;
        result.stats.seed_used = seed_used;
        result.stats.evaluations = std::nullopt;

        // Stop reason: cancellation/deadline > time_limit > max_depth > max_simulations.
        if (any_cancel) result.stop_reason = StopReason::Cancelled;
        else if (any_deadline) result.stop_reason = StopReason::Deadline;
        else if (any_time || (has_time_limit && elapsed_ms(clock, search_start) >= time_limit)) {
            result.stop_reason = StopReason::TimeLimit;
        } else if (any_depth) result.stop_reason = StopReason::MaxDepth;
        else result.stop_reason = StopReason::MaxSimulations;

        // Candidates: root children with visits > 0, sorted by visits desc then move index asc.
        std::sort(aggregated.begin(), aggregated.end(), [](const RootChildStat& a, const RootChildStat& b) {
            if (a.visits != b.visits) return a.visits > b.visits;
            return a.move.index < b.move.index;
        });
        std::vector<core::Move> legal_moves = root_legal;
        core::Move best_move = legal_moves.front();
        if (!aggregated.empty()) best_move = aggregated.front().move;
        result.best_move = best_move;
        const double log_n = std::log(static_cast<double>(std::max<std::uint64_t>(1, root_visits)));
        const std::size_t candidate_count = std::min<std::size_t>(aggregated.size(), max_candidates);
        result.candidates.reserve(candidate_count);
        for (std::size_t i = 0; i < candidate_count; ++i) {
            const RootChildStat& stat = aggregated[i];
            MoveStat move_stat;
            move_stat.move = stat.move;
            move_stat.visits = stat.visits;
            const double q = stat.visits > 0 ? stat.value_sum / static_cast<double>(stat.visits) : 0.0;
            move_stat.q = static_cast<float>(q);
            move_stat.prior = static_cast<float>(root_prior);
            move_stat.score = static_cast<float>(q + std::sqrt(2.0 * log_n / static_cast<double>(
                                                                               std::max<std::uint64_t>(1, stat.visits))));
            result.candidates.push_back(move_stat);
        }
        if (root_visits > 0) {
            double total_value = 0.0;
            for (const RootChildStat& stat : aggregated) total_value += stat.value_sum;
            result.root_value = static_cast<float>(total_value / static_cast<double>(root_visits));
        }
        result.pv = std::vector<core::Move>{best_move};
        finalize_elapsed();
        if (has_max_depth) {
            result.stats.depth = std::min(result.stats.depth, has_max_depth ? max_depth : result.stats.depth);
        }
        if (sink != nullptr && !any_cancel && !any_deadline) {
            // Ensure at least one progress snapshot even for multi-thread/fast searches.
            progress.threads_effective = workers;
            SearchProgress final_progress;
            final_progress.best_move = result.best_move;
            final_progress.candidates = result.candidates;
            final_progress.stats = result.stats;
            final_progress.engine_id = caps.engine_id;
            final_progress.engine_version = caps.engine_version;
            if (!progress.emitted) {
                try {
                    sink->on_progress(final_progress);
                } catch (...) {
                }
            }
        }
        return Result<SearchResult, SearchError>::ok(std::move(result));
    } catch (const std::exception& e) {
        return Result<SearchResult, SearchError>::err(
            SearchError{search_error_code::kInternal, std::string("classic-mcts internal error: ") + e.what(), false});
    } catch (...) {
        return Result<SearchResult, SearchError>::err(
            SearchError{search_error_code::kInternal, "classic-mcts internal error", false});
    }
}

}  // namespace five::search
