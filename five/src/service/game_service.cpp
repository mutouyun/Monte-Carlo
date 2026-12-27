#include "five/service/game_service.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>

#include "core/json.hpp"
#include "five/core/game.hpp"
#include "five/core/position.hpp"
#include "five/core/rule_config.hpp"
#include "five/core/rule_plugin.hpp"
#include "five/core/ruleset.hpp"
#include "five/search/classic_mcts.hpp"
#include "five/search/mocks.hpp"
#include "five/version.hpp"

namespace five::service {
namespace {

using Json = five::core::detail::Json;
using JsonObject = Json::Object;
using JsonArray = Json::Array;
using core::Game;
using core::Move;
using core::Player;
using core::Position;
using core::RuleConfig;
using core::RuleError;

RuleCompatibility rule_compatibility(const core::RuleInfo& info, std::uint32_t action_space_size) {
    return RuleCompatibility{info.rule_id, info.rule_version, info.config_hash, kInputEncodingVersion,
                             action_space_size};
}
using core::RuleInfo;
using core::RuleSet;
using core::Stone;
using search::EngineCapabilities;
using search::SearchConfig;
using search::SearchError;
using search::SearchProgress;
using search::SearchResult;
using search::SearchStats;

constexpr std::uint32_t kSearchSchemaVersion = 1;
constexpr const char* kDefaultEngine = "classic-mcts";

struct ProtocolErrorInfo {
    std::string code;
    std::string message;
    bool retryable = false;
    Json details;
    bool has_details = false;
    std::optional<std::uint64_t> request_id;
    std::optional<std::uint64_t> state_version;
};

struct CommandResult {
    bool ok = true;
    Json data;
    ProtocolErrorInfo error;
    std::vector<std::string> events_before;
    std::vector<std::string> events_after;
    std::function<void()> after_send;
    std::string session_id;
};

struct Identity {
    std::string engine_id;
    std::string engine_version;
    std::string evaluator_id;
    std::string evaluator_version;
    std::string model_id;
    std::string model_version;
    std::string model_sha256;
    bool fallback_used = false;
    std::string fallback_reason;
};

struct PlayerConfig {
    std::string type = "human";
    std::optional<std::string> difficulty;
    bool has_search = false;
    SearchRequest search;
};

struct MoveRecordInternal {
    std::uint32_t ply = 0;
    Move move{};
    Player color = Player::Black;
    std::string source = "human";
    std::optional<std::uint64_t> request_id;
    // Optional per-AI-move search trace (P2 GameRecord v1, G5):
    // visits = sparse [action_index, visits] pairs for reported candidates,
    // plus root_value / simulations / elapsed_ms. Human moves omit them.
    bool has_visits = false;
    Json visits;
    std::optional<double> root_value;
    std::optional<std::uint64_t> simulations;
    std::optional<std::uint64_t> elapsed_ms;
};

struct SearchRecord {
    std::uint32_t ply = 0;
    std::uint64_t request_id = 0;
    Json stats;
    Identity identity;
};

struct SearchJob;
struct Session;

struct ConnectionState : std::enable_shared_from_this<ConnectionState> {
    GameService* service = nullptr;
    ProtocolConnection::LineSink sink;
    std::string connection_id;
    std::mutex mutex;
    bool hello_done = false;
    std::string current_session;
    std::set<std::string> owned_sessions;
};

struct SearchJob {
    std::uint64_t request_id = 0;
    std::string purpose;
    std::string session_id;
    std::string connection_id;
    std::uint64_t state_version = 0;  // base version for search events
    std::chrono::steady_clock::time_point started;
    std::atomic<bool> cancel_flag{false};
    std::optional<search::IClock::TimePoint> deadline;
    std::atomic<bool> engine_done{false};
    std::mutex mutex;
    std::condition_variable cv;
    bool command_takes_over = false;
    bool finalized = false;
    std::string cancel_cause;  // guarded by job mutex
    bool has_result = false;
    bool has_error = false;
    SearchResult result;
    SearchError error;
    Identity identity;
    Position root;
    core::BoardGeometry geometry;
    SearchConfig config;
    ResolvedSearch resolved;
    std::string rule_config_hash;
    Json effective_search_json;
    Json limits_applied_json;
    std::uint32_t max_candidates = 8;
    std::shared_ptr<ConnectionState> conn;
    std::atomic<bool> progress_emitted{false};
};

struct Session {
    std::string session_id;
    std::string owner_connection;
    std::mutex mutex;
    std::uint64_t state_version = 0;
    std::shared_ptr<const RuleSet> ruleset;
    RuleInfo rule_info;
    std::unique_ptr<Game> game;
    bool has_game = false;
    PlayerConfig players[2];
    bool has_session_search = false;
    SearchRequest session_search;
    std::vector<MoveRecordInternal> history;
    std::vector<SearchRecord> search_records;
    std::shared_ptr<SearchJob> active_job;
    std::optional<std::uint64_t> seed;
    std::string game_id;
    std::string first_player = "black";
    std::chrono::system_clock::time_point started_at;
};

struct JobContextImpl final : search::JobContext {
    const SearchJob* job = nullptr;
    bool cancelled() const noexcept override { return job->cancel_flag.load(std::memory_order_relaxed); }
    std::optional<search::IClock::TimePoint> deadline() const noexcept override { return job->deadline; }
};

void emit_line(const std::shared_ptr<ConnectionState>& conn, const std::string& line) {
    if (!conn || !conn->sink) return;
    try {
        conn->sink(line);
    } catch (...) {
    }
}

Json coord_json(Move move, const core::BoardGeometry& geometry) {
    JsonObject o;
    o["x"] = Json(geometry.x_of(move.index));
    o["y"] = Json(geometry.y_of(move.index));
    return Json(std::move(o));
}

std::string hex16(std::uint64_t value) {
    char buffer[17];
    std::snprintf(buffer, sizeof(buffer), "%016llx", static_cast<unsigned long long>(value));
    return std::string(buffer);
}

Json parse_canonical_json(const std::string& text) {
    Json value;
    std::string error;
    Json::parse(text, value, error);
    return value;
}

Json make_event_line(const std::string& name, const std::string& session_id, Json payload) {
    JsonObject env;
    env["v"] = Json(1);
    env["kind"] = Json("evt");
    env["name"] = Json(name);
    if (!session_id.empty()) env["session"] = Json(session_id);
    env["payload"] = std::move(payload);
    return Json(std::move(env));
}

std::string event_line(const std::string& name, const std::string& session_id, Json payload) {
    return make_event_line(name, session_id, std::move(payload)).dump();
}

bool json_uint(const Json& value, std::uint64_t& out) {
    if (!value.is_integer()) return false;
    if (value.is_signed_integer()) {
        const std::int64_t v = value.as_int64();
        if (v < 0) return false;
        out = static_cast<std::uint64_t>(v);
        return true;
    }
    out = value.as_uint64();
    return true;
}

bool json_u32(const Json& value, std::uint32_t& out) {
    std::uint64_t v = 0;
    if (!json_uint(value, v) || v > 0xFFFFFFFFull) return false;
    out = static_cast<std::uint32_t>(v);
    return true;
}

bool parse_seed_string(const Json& value, std::uint64_t& out) {
    if (!value.is_string()) return false;
    const std::string& s = value.as_string();
    if (s.empty()) return false;
    if (s.size() > 1 && s[0] == '0') return false;
    std::uint64_t result = 0;
    for (const char c : s) {
        if (c < '0' || c > '9') return false;
        const std::uint64_t digit = static_cast<std::uint64_t>(c - '0');
        if (result > (std::numeric_limits<std::uint64_t>::max() - digit) / 10) return false;
        result = result * 10 + digit;
    }
    out = result;
    return true;
}

bool parse_search_request(const Json& payload, SearchRequest& out, std::string& message, std::string& field) {
    if (!payload.is_object()) {
        message = "search must be an object";
        field = "search";
        return false;
    }
    auto bad = [&](const std::string& f, const std::string& m) {
        field = f;
        message = m;
        return false;
    };
    auto u32_field = [&](const char* key, std::optional<std::uint32_t>& target) -> bool {
        const Json* v = payload.find(key);
        if (v == nullptr) return true;
        std::uint32_t parsed = 0;
        if (!json_u32(*v, parsed)) return bad(key, std::string(key) + " must be a non-negative 32-bit integer");
        target = parsed;
        return true;
    };
    auto str_field = [&](const char* key, std::optional<std::string>& target) -> bool {
        const Json* v = payload.find(key);
        if (v == nullptr) return true;
        if (!v->is_string()) return bad(key, std::string(key) + " must be a string");
        target = v->as_string();
        return true;
    };
    if (!u32_field("schema_version", out.schema_version)) return false;
    if (!str_field("engine_id", out.engine_id)) return false;
    if (!str_field("evaluator_id", out.evaluator_id)) return false;
    {
        const Json* v = payload.find("model_id");
        if (v != nullptr) {
            if (v->is_null()) out.model_id = std::string();
            else if (v->is_string()) out.model_id = v->as_string();
            else return bad("model_id", "model_id must be a string or null");
        }
    }
    if (!str_field("difficulty", out.difficulty)) return false;
    if (!u32_field("time_limit_ms", out.time_limit_ms)) return false;
    {
        const Json* v = payload.find("max_simulations");
        if (v != nullptr) {
            std::uint64_t parsed = 0;
            if (!json_uint(*v, parsed)) return bad("max_simulations", "max_simulations must be a non-negative integer");
            out.max_simulations = parsed;
        }
    }
    if (!u32_field("max_depth", out.max_depth)) return false;
    if (!u32_field("threads", out.threads)) return false;
    {
        const Json* v = payload.find("seed");
        if (v != nullptr) {
            std::uint64_t parsed = 0;
            if (!parse_seed_string(*v, parsed)) {
                return bad("seed", "seed must be a uint64 decimal string without leading zeros");
            }
            out.seed = parsed;
        }
    }
    if (!u32_field("max_candidates", out.max_candidates)) return false;
    {
        const Json* v = payload.find("engine_options");
        if (v != nullptr) {
            if (!v->is_object()) return bad("engine_options", "engine_options must be an object");
            out.engine_options_present = true;
            for (const auto& kv : v->as_object()) {
                if (kv.second.is_bool()) out.engine_options[kv.first] = kv.second.as_bool();
                else if (kv.second.is_signed_integer()) out.engine_options[kv.first] = static_cast<std::int64_t>(kv.second.as_int64());
                else if (kv.second.is_unsigned_integer()) out.engine_options[kv.first] = kv.second.as_uint64();
                else if (kv.second.is_double()) out.engine_options[kv.first] = kv.second.as_double();
                else if (kv.second.is_string()) out.engine_options[kv.first] = kv.second.as_string();
                else return bad("engine_options", "engine option values must be bool/int/number/string");
            }
        }
    }
    return true;
}

Json search_config_json(const SearchConfig& config, bool include_empty_model) {
    JsonObject o;
    o["schema_version"] = Json(config.schema_version);
    if (!config.engine_id.empty()) o["engine_id"] = Json(config.engine_id);
    if (!config.evaluator_id.empty()) o["evaluator_id"] = Json(config.evaluator_id);
    if (!config.model_id.empty()) o["model_id"] = Json(config.model_id);
    else if (include_empty_model) o["model_id"] = Json(nullptr);
    if (config.time_limit_ms) o["time_limit_ms"] = Json(*config.time_limit_ms);
    if (config.max_simulations) o["max_simulations"] = Json(*config.max_simulations);
    if (config.max_depth) o["max_depth"] = Json(*config.max_depth);
    o["threads"] = Json(config.threads);
    if (config.seed) o["seed"] = Json(std::to_string(*config.seed));
    o["max_candidates"] = Json(config.max_candidates);
    if (!config.engine_options.empty()) {
        JsonObject eo;
        for (const auto& kv : config.engine_options) {
            if (std::holds_alternative<bool>(kv.second)) eo[kv.first] = Json(std::get<bool>(kv.second));
            else if (std::holds_alternative<std::int64_t>(kv.second)) eo[kv.first] = Json(std::get<std::int64_t>(kv.second));
            else if (std::holds_alternative<std::uint64_t>(kv.second)) eo[kv.first] = Json(std::get<std::uint64_t>(kv.second));
            else if (std::holds_alternative<double>(kv.second)) eo[kv.first] = Json(std::get<double>(kv.second));
            else eo[kv.first] = Json(std::get<std::string>(kv.second));
        }
        o["engine_options"] = Json(std::move(eo));
    }
    return Json(std::move(o));
}

Json search_request_json(const SearchRequest& request, bool effective_style) {
    if (effective_style) {
        SearchConfig config;
        config.engine_id = request.engine_id.value_or("");
        config.time_limit_ms = request.time_limit_ms;
        config.max_simulations = request.max_simulations;
        config.max_depth = request.max_depth;
        config.threads = request.threads.value_or(1);
        config.max_candidates = request.max_candidates.value_or(8);
        config.seed = request.seed;
        config.engine_options = request.engine_options;
        return search_config_json(config, false);
    }
    JsonObject o;
    if (request.schema_version) o["schema_version"] = Json(*request.schema_version);
    if (request.engine_id) o["engine_id"] = Json(*request.engine_id);
    if (request.evaluator_id) o["evaluator_id"] = Json(*request.evaluator_id);
    if (request.model_id) {
        if (request.model_id->empty()) o["model_id"] = Json(nullptr);
        else o["model_id"] = Json(*request.model_id);
    }
    if (request.difficulty) o["difficulty"] = Json(*request.difficulty);
    if (request.time_limit_ms) o["time_limit_ms"] = Json(*request.time_limit_ms);
    if (request.max_simulations) o["max_simulations"] = Json(*request.max_simulations);
    if (request.max_depth) o["max_depth"] = Json(*request.max_depth);
    if (request.threads) o["threads"] = Json(*request.threads);
    if (request.seed) o["seed"] = Json(std::to_string(*request.seed));
    if (request.max_candidates) o["max_candidates"] = Json(*request.max_candidates);
    if (request.engine_options_present) {
        JsonObject eo;
        for (const auto& kv : request.engine_options) {
            if (std::holds_alternative<bool>(kv.second)) eo[kv.first] = Json(std::get<bool>(kv.second));
            else if (std::holds_alternative<std::int64_t>(kv.second)) eo[kv.first] = Json(std::get<std::int64_t>(kv.second));
            else if (std::holds_alternative<std::uint64_t>(kv.second)) eo[kv.first] = Json(std::get<std::uint64_t>(kv.second));
            else if (std::holds_alternative<double>(kv.second)) eo[kv.first] = Json(std::get<double>(kv.second));
            else eo[kv.first] = Json(std::get<std::string>(kv.second));
        }
        o["engine_options"] = Json(std::move(eo));
    }
    return Json(std::move(o));
}

bool parse_player_spec(const Json& value, PlayerConfig& out, std::string& message, std::string& field) {
    if (!value.is_object()) {
        message = "player must be an object";
        field = "players";
        return false;
    }
    const Json* type = value.find("type");
    if (type == nullptr || !type->is_string() || (type->as_string() != "human" && type->as_string() != "ai")) {
        message = "player.type must be \"human\" or \"ai\"";
        field = "players.type";
        return false;
    }
    out.type = type->as_string();
    const Json* difficulty = value.find("difficulty");
    if (difficulty != nullptr && !difficulty->is_null()) {
        if (!difficulty->is_string()) {
            message = "player.difficulty must be a string";
            field = "players.difficulty";
            return false;
        }
        out.difficulty = difficulty->as_string();
    }
    const Json* search = value.find("search");
    if (search != nullptr && !search->is_null()) {
        SearchRequest request;
        if (!parse_search_request(*search, request, message, field)) return false;
        out.has_search = true;
        out.search = std::move(request);
    }
    return true;
}

Json player_json(const PlayerConfig& player) {
    JsonObject o;
    o["type"] = Json(player.type);
    if (player.difficulty) o["difficulty"] = Json(*player.difficulty);
    if (player.has_search) o["search"] = search_request_json(player.search, false);
    return Json(std::move(o));
}

Json candidates_json(const std::vector<search::MoveStat>& candidates, const core::BoardGeometry& geometry) {
    JsonArray array;
    for (const auto& candidate : candidates) {
        JsonObject item = coord_json(candidate.move, geometry).as_object();
        item["visits"] = Json(candidate.visits);
        item["q"] = Json(static_cast<double>(candidate.q));
        item["prior"] = Json(static_cast<double>(candidate.prior));
        item["score"] = Json(static_cast<double>(candidate.score));
        array.emplace_back(std::move(item));
    }
    return Json(std::move(array));
}

Json stats_json(const SearchStats& stats, const Identity& identity) {
    JsonObject o;
    o["elapsed_ms"] = Json(stats.elapsed_ms);
    o["simulations"] = Json(stats.simulations);
    if (stats.evaluations) o["evaluations"] = Json(*stats.evaluations);
    o["nodes"] = Json(std::max<std::uint64_t>(1, stats.nodes));
    o["depth"] = Json(stats.depth);
    o["nps"] = Json(stats.nps);
    o["threads_effective"] = Json(stats.threads_effective);
    o["seed_used"] = Json(std::to_string(stats.seed_used));
    o["engine_id"] = Json(identity.engine_id);
    if (!identity.engine_version.empty()) o["engine_version"] = Json(identity.engine_version);
    if (!identity.evaluator_id.empty()) {
        o["evaluator_id"] = Json(identity.evaluator_id);
        if (!identity.evaluator_version.empty()) o["evaluator_version"] = Json(identity.evaluator_version);
    }
    if (!identity.model_id.empty()) {
        o["model_id"] = Json(identity.model_id);
        if (!identity.model_version.empty()) o["model_version"] = Json(identity.model_version);
        if (!identity.model_sha256.empty()) o["model_sha256"] = Json(identity.model_sha256);
    } else {
        o["model_id"] = Json(nullptr);
    }
    o["fallback_used"] = Json(identity.fallback_used);
    if (identity.fallback_used) o["fallback_reason"] = Json(identity.fallback_reason);
    else o["fallback_reason"] = Json(nullptr);
    return Json(std::move(o));
}

std::string map_search_error_code(const SearchError& error) {
    if (error.code == search::search_error_code::kInvalidConfig) return "invalid_config";
    if (error.code == search::search_error_code::kEngineNotFound) return "unknown_engine";
    if (error.code == search::search_error_code::kEngineVersionUnsupported) return "unknown_engine";
    if (error.code == search::search_error_code::kInvalidPosition) return "invalid_request";
    return "engine_failed";
}

std::string stop_reason_string(search::StopReason reason) {
    return search::to_string(reason);
}

}  // namespace

struct GameService::Impl {
    explicit Impl(GameService& owner);
    ~Impl();

    GameService& service;
    const search::EngineRegistry& engines() const;
    const ModelRegistry& models() const;

    std::mutex sessions_mutex;
    std::unordered_map<std::string, std::shared_ptr<Session>> sessions;
    std::atomic<std::uint64_t> next_session_id{0};
    std::atomic<std::uint64_t> next_request_id{0};
    std::atomic<std::uint64_t> next_connection_id{0};

    struct Worker {
        std::thread thread;
        std::atomic<bool> done{false};
    };
    std::mutex workers_mutex;
    std::condition_variable workers_cv;
    std::vector<std::shared_ptr<Worker>> workers;
    std::thread reaper;
    bool shutting_down = false;

    // session helpers (lock order: connection -> session -> job -> workers)
    std::shared_ptr<Session> find_session_locked(const std::string& session_id, const std::string& owner);
    std::shared_ptr<Session> create_waiting_session(const std::string& owner, const std::string& preferred_id = {});
    void remove_session(const std::string& session_id);

    // JSON builders (session mutex held by caller)
    std::string compute_phase_locked(const Session& session) const;
    Json game_result_locked(const Session& session) const;
    Json state_snapshot_locked(const Session& session) const;
    Json record_locked(const Session& session) const;
    Json hello_data_locked(ConnectionState& conn, const Json& payload, ProtocolErrorInfo& error);
    Json limits_json() const;
    Json build_search_finished_payload(const SearchJob& job, const std::string& outcome,
                                       const std::string& stop_reason,
                                       const std::string& cancel_cause,
                                       const std::optional<ProtocolErrorInfo>& error) const;

    // job lifecycle
    std::shared_ptr<SearchJob> create_job(const std::shared_ptr<ConnectionState>& conn,
                                          const Session& session, const std::string& purpose,
                                          ResolvedSearch&& resolved, const SearchRequest& merged,
                                          const std::string& rule_config_hash);
    void launch_worker(std::shared_ptr<Session> session, std::shared_ptr<SearchJob> job);
    void run_job_engine(const std::shared_ptr<Session>& session, const std::shared_ptr<SearchJob>& job);
    void finalize_natural(const std::shared_ptr<Session>& session, const std::shared_ptr<SearchJob>& job);
    void takeover_job(const std::shared_ptr<SearchJob>& job, const std::string& cause);
    std::vector<std::string> finalize_cancelled_collect(Session& session, const std::shared_ptr<SearchJob>& job,
                                                        const std::string& cause, bool emit_ai_state);

    // command handlers
    CommandResult handle_hello(ConnectionState& conn, const Json& payload);
    CommandResult handle_new_game(ConnectionState& conn, const Json& payload, const std::string& requested_session);
    CommandResult handle_make_move(ConnectionState& conn, std::shared_ptr<Session> session, const Json& payload);
    CommandResult handle_request_search(ConnectionState& conn, std::shared_ptr<Session> session,
                                        const Json& payload, const std::string& purpose);
    CommandResult handle_cancel(ConnectionState& conn, std::shared_ptr<Session> session, const Json& payload);
    CommandResult handle_undo(ConnectionState& conn, std::shared_ptr<Session> session, const Json& payload);
    CommandResult handle_set_options(ConnectionState& conn, std::shared_ptr<Session> session, const Json& payload);
    CommandResult handle_get_state(ConnectionState& conn, std::shared_ptr<Session> session, const Json& payload);
    CommandResult handle_get_legal_moves(ConnectionState& conn, std::shared_ptr<Session> session, const Json& payload);
    CommandResult handle_get_record(ConnectionState& conn, std::shared_ptr<Session> session, const Json& payload);
    CommandResult handle_unknown(std::shared_ptr<Session> session);

    CommandResult dispatch(ConnectionState& conn, const std::string& name, const Json& payload,
                           const std::string& requested_session);

    std::shared_ptr<SearchJob> active_job_of(const std::shared_ptr<Session>& session);
    bool wait_until_idle(int timeout_ms) const;
    void silent_finalize_for_disconnect(Session& session);
};

namespace {

CommandResult make_error_result(std::string code, std::string message, bool retryable = false,
                                Json details = Json(), bool has_details = false,
                                std::optional<std::uint64_t> request_id = std::nullopt,
                                std::optional<std::uint64_t> state_version = std::nullopt,
                                std::string session_id = {}) {
    CommandResult result;
    result.ok = false;
    result.error.code = std::move(code);
    result.error.message = std::move(message);
    result.error.retryable = retryable;
    result.error.details = std::move(details);
    result.error.has_details = has_details;
    result.error.request_id = request_id;
    result.error.state_version = state_version;
    result.session_id = std::move(session_id);
    return result;
}

Json error_details_field(const std::string& field) {
    JsonObject o;
    o["field"] = Json(field);
    return Json(std::move(o));
}

Json error_details_version(std::uint64_t current) {
    JsonObject o;
    o["current_state_version"] = Json(current);
    return Json(std::move(o));
}

int player_index(Player player) { return player == Player::Black ? 0 : 1; }

std::optional<Player> color_from_string(const std::string& value) {
    if (value == "black") return Player::Black;
    if (value == "white") return Player::White;
    return std::nullopt;
}

}  // namespace

// ===========================================================================
// GameService::Impl lifecycle / registries
// ===========================================================================

GameService::Impl::Impl(GameService& owner) : service(owner) {
    reaper = std::thread([this] {
        for (;;) {
            std::vector<std::shared_ptr<Worker>> to_join;
            bool exit = false;
            {
                std::unique_lock<std::mutex> lock(workers_mutex);
                workers_cv.wait(lock, [this] {
                    if (shutting_down) return true;
                    for (const auto& worker : workers) {
                        if (worker->done.load()) return true;
                    }
                    return false;
                });
                auto it = workers.begin();
                while (it != workers.end()) {
                    if ((*it)->done.load()) {
                        to_join.push_back(*it);
                        it = workers.erase(it);
                    } else {
                        ++it;
                    }
                }
                if (shutting_down && workers.empty() && to_join.empty()) exit = true;
            }
            for (auto& worker : to_join) {
                if (worker->thread.joinable()) worker->thread.join();
            }
            if (exit) break;
        }
    });
}

GameService::Impl::~Impl() {
    // Cancel any remaining active jobs and wait for their engines; do not emit events.
    std::vector<std::shared_ptr<Session>> remaining;
    {
        std::lock_guard<std::mutex> lock(sessions_mutex);
        for (auto& kv : sessions) remaining.push_back(kv.second);
        sessions.clear();
    }
    for (auto& session : remaining) {
        std::lock_guard<std::mutex> lock(session->mutex);
        if (session->active_job) {
            auto job = session->active_job;
            {
                std::lock_guard<std::mutex> jl(job->mutex);
                job->command_takes_over = true;
                job->cancel_cause = "shutdown";
            }
            job->cancel_flag.store(true);
            std::unique_lock<std::mutex> jl(job->mutex);
            job->cv.wait(jl, [&] { return job->engine_done.load(); });
            job->finalized = true;
            session->active_job.reset();
        }
    }
    {
        std::lock_guard<std::mutex> lock(workers_mutex);
        shutting_down = true;
    }
    workers_cv.notify_all();
    if (reaper.joinable()) reaper.join();
    // Defensive: reap any threads still tracked.
    std::vector<std::shared_ptr<Worker>> leftover;
    {
        std::lock_guard<std::mutex> lock(workers_mutex);
        leftover = workers;
        workers.clear();
    }
    for (auto& worker : leftover) {
        if (worker->thread.joinable()) worker->thread.join();
    }
}

const search::EngineRegistry& GameService::Impl::engines() const {
    const auto& options = service.options();
    return options.engine_registry != nullptr ? *options.engine_registry : search::EngineRegistry::builtin();
}

const ModelRegistry& GameService::Impl::models() const {
    const auto& options = service.options();
    return options.model_registry != nullptr ? *options.model_registry : builtin_model_registry();
}

std::shared_ptr<Session> GameService::Impl::find_session_locked(const std::string& session_id,
                                                                const std::string& owner) {
    std::lock_guard<std::mutex> lock(sessions_mutex);
    auto it = sessions.find(session_id);
    if (it == sessions.end()) return nullptr;
    if (it->second->owner_connection != owner) return nullptr;
    return it->second;
}

std::shared_ptr<Session> GameService::Impl::create_waiting_session(const std::string& owner,
                                                                    const std::string& preferred_id) {
    const auto& options = service.options();
    auto ruleset_result = core::RuleRegistry::builtin().create_ruleset(
        options.default_rule_id, options.default_rule_version, RuleConfig{});
    if (ruleset_result.is_err()) return nullptr;
    std::shared_ptr<const RuleSet> ruleset(std::move(ruleset_result.value()));
    auto session = std::make_shared<Session>();
    session->session_id = preferred_id.empty()
                              ? "s" + std::to_string(next_session_id.fetch_add(1) + 1)
                              : preferred_id;
    session->owner_connection = owner;
    session->ruleset = ruleset;
    session->rule_info = ruleset->info();
    session->state_version = 0;
    session->has_game = false;
    session->players[0].type = "human";
    session->players[1].type = "ai";
    session->players[1].difficulty = options.default_difficulty;
    session->first_player = "black";
    {
        std::lock_guard<std::mutex> lock(sessions_mutex);
        sessions.emplace(session->session_id, session);
    }
    return session;
}

void GameService::Impl::remove_session(const std::string& session_id) {
    std::lock_guard<std::mutex> lock(sessions_mutex);
    sessions.erase(session_id);
}

std::shared_ptr<SearchJob> GameService::Impl::active_job_of(const std::shared_ptr<Session>& session) {
    std::lock_guard<std::mutex> lock(session->mutex);
    return session->active_job;
}

// ===========================================================================
// State snapshot / result / record JSON
// ===========================================================================

std::string GameService::Impl::compute_phase_locked(const Session& session) const {
    if (!session.has_game) return "waiting";
    if (session.active_job && session.active_job->purpose == "ai_move") return "ai_thinking";
    const core::TerminalState terminal = session.ruleset->terminal(session.game->position());
    if (terminal.is_terminal()) return "game_over";
    const Player side = session.game->position().side_to_move();
    return session.players[player_index(side)].type == "ai" ? "ai_turn" : "human_turn";
}

Json GameService::Impl::game_result_locked(const Session& session) const {
    if (!session.has_game) return Json(nullptr);
    const Position& position = session.game->position();
    const core::TerminalState terminal = session.ruleset->terminal(position);
    if (!terminal.is_terminal()) return Json(nullptr);
    JsonObject result;
    result["state_version"] = Json(session.state_version);
    if (terminal.status == core::GameStatus::Draw) {
        result["winner"] = Json("draw");
        result["reason"] = Json("draw");
        result["draw_reason"] = Json("full_board");
    } else {
        result["winner"] = Json(terminal.winner.has_value() ? core::to_string(*terminal.winner) : "black");
        result["reason"] = Json("five");
        const std::vector<Move> line = session.ruleset->winning_line(position);
        if (!line.empty()) {
            JsonArray cells;
            for (const Move& move : line) cells.emplace_back(coord_json(move, position.geometry()));
            result["winning_cells"] = Json(std::move(cells));
        }
    }
    return Json(std::move(result));
}

Json GameService::Impl::state_snapshot_locked(const Session& session) const {
    JsonObject state;
    state["session"] = Json(session.session_id);
    state["state_version"] = Json(session.state_version);
    state["rule_id"] = Json(session.rule_info.rule_id);
    state["rule_version"] = Json(session.rule_info.rule_version);
    state["rule_config"] = parse_canonical_json(session.rule_info.config.canonical_json());
    state["config_hash"] = Json(session.rule_info.config_hash);
    state["config_hash_alg"] = Json(session.rule_info.config_hash_alg);
    state["hash_version"] = Json(session.rule_info.hash_version);
    const core::BoardGeometry geometry = session.ruleset->geometry();
    JsonObject geometry_json;
    geometry_json["size"] = Json(geometry.board_size());
    geometry_json["win_length"] = Json(session.rule_info.config.win_length);
    state["geometry"] = Json(std::move(geometry_json));
    JsonArray cells;
    JsonArray legal_moves;
    Position position = session.has_game ? session.game->position() : session.ruleset->initial_position();
    if (session.has_game) state["position_hash"] = Json(hex16(position.position_hash()));
    const std::uint32_t space = geometry.action_space_size();
    for (std::uint32_t i = 0; i < space; ++i) {
        const Stone stone = session.has_game ? position.stone_at(i) : Stone::Empty;
        if (stone == Stone::Black) cells.emplace_back(Json("black"));
        else if (stone == Stone::White) cells.emplace_back(Json("white"));
        else cells.emplace_back(Json(nullptr));
    }
    state["cells"] = Json(std::move(cells));
    Player side = session.has_game ? position.side_to_move() : Player::Black;
    state["side_to_move"] = Json(core::to_string(side));
    state["phase"] = Json(compute_phase_locked(session));
    if (session.has_game && position.last_move().has_value()) {
        state["last_move"] = coord_json(*position.last_move(), geometry);
    } else {
        state["last_move"] = Json(nullptr);
    }
    JsonArray history;
    for (const MoveRecordInternal& record : session.history) {
        JsonObject item;
        item["ply"] = Json(record.ply);
        item["color"] = Json(core::to_string(record.color));
        item["x"] = Json(geometry.x_of(record.move.index));
        item["y"] = Json(geometry.y_of(record.move.index));
        item["source"] = Json(record.source);
        if (record.request_id) item["request_id"] = Json(*record.request_id);
        history.emplace_back(std::move(item));
    }
    state["move_history"] = Json(std::move(history));
    state["move_count"] = Json(static_cast<std::uint64_t>(session.history.size()));
    if (session.has_game) {
        const auto legal = session.ruleset->legal_moves(position);
        if (legal.is_ok()) {
            for (const Move& move : legal.value()) legal_moves.emplace_back(coord_json(move, geometry));
        }
    }
    state["legal_moves"] = Json(std::move(legal_moves));
    JsonObject players;
    players["black"] = player_json(session.players[0]);
    players["white"] = player_json(session.players[1]);
    state["players"] = Json(std::move(players));
    state["result"] = game_result_locked(session);
    const bool active_ai = session.active_job && session.active_job->purpose == "ai_move";
    if (active_ai) state["active_request_id"] = Json(session.active_job->request_id);
    else state["active_request_id"] = Json(nullptr);
    return Json(std::move(state));
}

Json GameService::Impl::record_locked(const Session& session) const {
    const auto& options = service.options();
    const core::BoardGeometry geometry = session.ruleset->geometry();
    JsonObject record;
    record["schema_version"] = Json("1.0");
    record["protocol_version"] = Json(options.protocol_version);
    record["session"] = Json(session.session_id);
    record["core_schema_version"] = Json(five::kGameRecordSchemaVersion);
    record["game_id"] = Json(session.game_id.empty() ? "game-" + session.session_id : session.game_id);
    if (session.seed) record["seed"] = Json(std::to_string(*session.seed));
    record["started_at_ms"] = Json(static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(session.started_at.time_since_epoch()).count()));
    record["rule_id"] = Json(session.rule_info.rule_id);
    record["rule_version"] = Json(session.rule_info.rule_version);
    record["rule_config"] = parse_canonical_json(session.rule_info.config.canonical_json());
    record["config_hash"] = Json(session.rule_info.config_hash);
    record["config_hash_alg"] = Json(session.rule_info.config_hash_alg);
    record["rule_config_schema_version"] = Json(session.rule_info.config_schema_version);
    record["hash_version"] = Json(session.rule_info.hash_version);
    record["input_encoding_version"] = Json(five::kInputEncodingVersion);
    record["api_version"] = Json(five::kCoreApiVersion);
    record["app_version"] = Json(options.app_version);
    JsonObject players;
    players["black"] = player_json(session.players[0]);
    players["white"] = player_json(session.players[1]);
    record["players"] = Json(std::move(players));
    record["first_player"] = Json(session.first_player);
    JsonArray moves;
    for (const MoveRecordInternal& item : session.history) {
        JsonObject entry;
        entry["ply"] = Json(item.ply);
        entry["color"] = Json(core::to_string(item.color));
        entry["x"] = Json(geometry.x_of(item.move.index));
        entry["y"] = Json(geometry.y_of(item.move.index));
        entry["source"] = Json(item.source);
        if (item.request_id) entry["request_id"] = Json(*item.request_id);
        if (item.has_visits) entry["visits"] = item.visits;
        if (item.root_value.has_value()) entry["root_value"] = Json(*item.root_value);
        if (item.simulations.has_value()) entry["simulations"] = Json(*item.simulations);
        if (item.elapsed_ms.has_value()) entry["elapsed_ms"] = Json(*item.elapsed_ms);
        moves.emplace_back(std::move(entry));
    }
    record["moves"] = Json(std::move(moves));
    record["final_state_version"] = Json(session.state_version);
    record["result"] = game_result_locked(session);
    if (session.has_game) {
        record["final_hash"] = Json(hex16(session.game->position().position_hash()));
    }
    if (!session.search_records.empty()) {
        JsonArray search_stats;
        for (const SearchRecord& entry : session.search_records) {
            JsonObject item;
            item["ply"] = Json(entry.ply);
            item["request_id"] = Json(entry.request_id);
            item["stats"] = entry.stats;
            search_stats.emplace_back(std::move(item));
        }
        record["search_stats"] = Json(std::move(search_stats));
        const SearchRecord& last = session.search_records.back();
        record["engine_id"] = Json(last.identity.engine_id);
        record["engine_version"] = last.identity.engine_version.empty() ? Json(nullptr) : Json(last.identity.engine_version);
        record["evaluator_id"] =
            last.identity.evaluator_id.empty() ? Json(nullptr) : Json(last.identity.evaluator_id);
        record["evaluator_version"] =
            last.identity.evaluator_version.empty() ? Json(nullptr) : Json(last.identity.evaluator_version);
        record["model_id"] = last.identity.model_id.empty() ? Json(nullptr) : Json(last.identity.model_id);
        record["model_version"] = last.identity.model_version.empty() ? Json(nullptr) : Json(last.identity.model_version);
        record["model_sha256"] = last.identity.model_sha256.empty() ? Json(nullptr) : Json(last.identity.model_sha256);
    }
    {
        std::vector<std::string> engine_ids;
        std::vector<std::string> model_ids;
        for (const SearchRecord& entry : session.search_records) {
            if (std::find(engine_ids.begin(), engine_ids.end(), entry.identity.engine_id) == engine_ids.end()) {
                engine_ids.push_back(entry.identity.engine_id);
            }
            if (!entry.identity.model_id.empty() &&
                std::find(model_ids.begin(), model_ids.end(), entry.identity.model_id) == model_ids.end()) {
                model_ids.push_back(entry.identity.model_id);
            }
        }
        JsonArray engine_ids_json;
        for (const auto& id : engine_ids) engine_ids_json.emplace_back(Json(id));
        record["engine_ids"] = Json(std::move(engine_ids_json));
        JsonArray model_ids_json;
        for (const auto& id : model_ids) model_ids_json.emplace_back(Json(id));
        record["model_ids"] = Json(std::move(model_ids_json));
    }
    return Json(std::move(record));
}

Json GameService::Impl::limits_json() const {
    const SearchLimits& limits = service.options().limits;
    JsonObject out;
    JsonObject time_ms;
    time_ms["min"] = Json(limits.time_ms.min);
    time_ms["max"] = Json(limits.time_ms.max);
    time_ms["default"] = Json(limits.default_time_ms);
    out["time_ms"] = Json(std::move(time_ms));
    JsonObject sims;
    sims["min"] = Json(limits.max_simulations.min);
    sims["max"] = Json(limits.max_simulations.max);
    out["max_simulations"] = Json(std::move(sims));
    JsonObject depth;
    depth["min"] = Json(limits.max_depth.min);
    depth["max"] = Json(limits.max_depth.max);
    out["max_depth"] = Json(std::move(depth));
    JsonObject threads;
    threads["min"] = Json(limits.threads.min);
    threads["max"] = Json(limits.threads.max);
    out["threads"] = Json(std::move(threads));
    JsonObject candidates;
    candidates["min"] = Json(limits.max_candidates.min);
    candidates["max"] = Json(limits.max_candidates.max);
    out["max_candidates"] = Json(std::move(candidates));
    return Json(std::move(out));
}

Json GameService::Impl::hello_data_locked(ConnectionState& conn, const Json& payload, ProtocolErrorInfo& error) {
    const auto& options = service.options();
    if (!payload.is_object()) {
        error = ProtocolErrorInfo{"invalid_request", "hello payload must be an object", false, Json(), false};
        return Json();
    }
    const Json* protocol_version = payload.find("protocol_version");
    if (protocol_version == nullptr || !protocol_version->is_string()) {
        error = ProtocolErrorInfo{"invalid_request", "hello.protocol_version is required (string)", false, Json(), false};
        return Json();
    }
    const std::string& version = protocol_version->as_string();
    const std::size_t dot = version.find('.');
    if (dot == std::string::npos || version.substr(0, dot) != "1") {
        JsonObject details;
        JsonArray supported;
        supported.emplace_back(Json("1.0"));
        details["supported_versions"] = Json(std::move(supported));
        error = ProtocolErrorInfo{"unsupported", "unsupported protocol_version " + version, false,
                                  Json(std::move(details)), true};
        return Json();
    }
    const Json* client = payload.find("client");
    if (client == nullptr || !client->is_object()) {
        error = ProtocolErrorInfo{"invalid_request", "hello.client is required (object)", false, Json(), false};
        return Json();
    }
    const Json* client_name = client->find("name");
    const Json* client_version = client->find("version");
    if (client_name == nullptr || !client_name->is_string() || client_version == nullptr ||
        !client_version->is_string()) {
        error = ProtocolErrorInfo{"invalid_request", "hello.client.name/version must be strings", false, Json(), false};
        return Json();
    }
    const Json* caps = payload.find("capabilities");
    if (caps == nullptr || !caps->is_array()) {
        error = ProtocolErrorInfo{"invalid_request", "hello.capabilities must be an array", false, Json(), false};
        return Json();
    }
    std::set<std::string> client_caps;
    for (const Json& item : caps->as_array()) {
        if (!item.is_string()) {
            error = ProtocolErrorInfo{"invalid_request", "hello.capabilities entries must be strings", false, Json(), false};
            return Json();
        }
        client_caps.insert(item.as_string());
    }
    const Json* encodings = payload.find("accept_encodings");
    if (encodings != nullptr) {
        if (!encodings->is_array()) {
            error = ProtocolErrorInfo{"invalid_request", "hello.accept_encodings must be an array", false, Json(), false};
            return Json();
        }
        bool accepts_json = false;
        for (const Json& item : encodings->as_array()) {
            if (item.is_string() && item.as_string() == "json") accepts_json = true;
        }
        if (!accepts_json) {
            JsonObject details;
            JsonArray supported;
            supported.emplace_back(Json("json"));
            details["accept_encodings"] = Json(std::move(supported));
            error = ProtocolErrorInfo{"unsupported", "only json encoding is supported", false,
                                      Json(std::move(details)), true};
            return Json();
        }
    }

    if (!conn.hello_done || conn.current_session.empty() || conn.owned_sessions.count(conn.current_session) == 0) {
        auto session = create_waiting_session(conn.connection_id);
        if (!session) {
            error = ProtocolErrorInfo{"internal", "cannot create default session", true, Json(), false};
            return Json();
        }
        conn.current_session = session->session_id;
        conn.owned_sessions.insert(session->session_id);
    }
    conn.hello_done = true;
    auto session = find_session_locked(conn.current_session, conn.connection_id);
    if (!session) {
        error = ProtocolErrorInfo{"internal", "default session disappeared", true, Json(), false};
        return Json();
    }

    const std::vector<std::string> server_caps = {"thinking_candidates", "search_stats", "legal_moves",
                                                  "winning_cells",       "undo",         "hint",
                                                  "record",              "set_options_search"};
    JsonObject data;
    data["protocol_version"] = Json(options.protocol_version);
    JsonObject server;
    server["name"] = Json(options.server_name);
    server["version"] = Json(options.server_version);
    data["server"] = Json(std::move(server));
    JsonArray negotiated;
    for (const auto& cap : server_caps) {
        if (client_caps.count(cap) != 0) negotiated.emplace_back(Json(cap));
    }
    data["capabilities"] = Json(std::move(negotiated));
    {
        JsonObject session_json;
        session_json["session_id"] = Json(session->session_id);
        session_json["state_version"] = Json(session->state_version);
        data["session"] = Json(std::move(session_json));
    }

    // rules
    JsonArray rules;
    for (const auto& plugin : core::RuleRegistry::builtin().list()) {
        JsonObject rule;
        rule["rule_id"] = Json(plugin.rule_id);
        rule["rule_version"] = Json(plugin.rule_version);
        rule["config_schema_version"] = Json(plugin.config_schema_version);
        rule["api_version"] = Json(plugin.api_version);
        rule["display_name"] = Json(plugin.display_name);
        rule["description"] = Json(plugin.description);
        JsonObject capabilities;
        capabilities["min_board_size"] = Json(plugin.capabilities.min_board_size);
        capabilities["max_board_size"] = Json(plugin.capabilities.max_board_size);
        capabilities["min_win_length"] = Json(plugin.capabilities.min_win_length);
        capabilities["max_win_length"] = Json(plugin.capabilities.max_win_length);
        JsonArray ar;
        for (const auto& item : plugin.capabilities.draw_modes) ar.emplace_back(Json(item));
        capabilities["draw_modes"] = Json(std::move(ar));
        ar = JsonArray();
        for (const auto& item : plugin.capabilities.first_players) ar.emplace_back(Json(item));
        capabilities["first_players"] = Json(std::move(ar));
        ar = JsonArray();
        for (const auto& item : plugin.capabilities.forbidden_modes) ar.emplace_back(Json(item));
        capabilities["forbidden_modes"] = Json(std::move(ar));
        ar = JsonArray();
        for (const auto& item : plugin.capabilities.openings) ar.emplace_back(Json(item));
        capabilities["openings"] = Json(std::move(ar));
        capabilities["configurable_overline_win"] = Json(plugin.capabilities.configurable_overline_win);
        capabilities["has_forbidden"] = Json(plugin.capabilities.has_forbidden);
        capabilities["has_opening"] = Json(plugin.capabilities.has_opening);
        capabilities["supports_draw"] = Json(plugin.capabilities.supports_draw);
        capabilities["symmetry_group"] = Json(plugin.capabilities.symmetry_group);
        capabilities["action_kind"] = Json(plugin.capabilities.action_kind);
        rule["capabilities"] = Json(std::move(capabilities));

        // config_schema (JSON Schema subset driven by RuleCapabilities/defaults)
        JsonObject schema;
        schema["type"] = Json("object");
        JsonObject properties;
        auto prop = [&](const char* name, Json value) { properties[name] = std::move(value); };
        {
            JsonObject p; p["type"] = Json("integer"); p["const"] = Json(1); p["default"] = Json(1);
            prop("schema_version", Json(std::move(p)));
        }
        {
            JsonObject p; p["type"] = Json("integer"); p["minimum"] = Json(plugin.capabilities.min_board_size);
            p["maximum"] = Json(plugin.capabilities.max_board_size);
            p["default"] = Json(plugin.default_config.board_size);
            p["title"] = Json("Board size");
            prop("board_size", Json(std::move(p)));
        }
        {
            JsonObject p; p["type"] = Json("integer"); p["minimum"] = Json(plugin.capabilities.min_win_length);
            p["maximum"] = Json(plugin.capabilities.max_win_length);
            p["default"] = Json(plugin.default_config.win_length);
            p["title"] = Json("Win length");
            prop("win_length", Json(std::move(p)));
        }
        {
            JsonObject p; p["type"] = Json("boolean"); p["default"] = Json(plugin.default_config.overline_win);
            p["title"] = Json("Overline wins");
            prop("overline_win", Json(std::move(p)));
        }
        {
            JsonObject p; p["type"] = Json("string");
            JsonArray e; for (const auto& item : plugin.capabilities.first_players) e.emplace_back(Json(item));
            p["enum"] = Json(std::move(e)); p["default"] = Json(plugin.default_config.first_player);
            prop("first_player", Json(std::move(p)));
        }
        {
            JsonObject p; p["type"] = Json("string");
            JsonArray e; for (const auto& item : plugin.capabilities.draw_modes) e.emplace_back(Json(item));
            p["enum"] = Json(std::move(e)); p["default"] = Json(plugin.default_config.draw);
            prop("draw", Json(std::move(p)));
        }
        {
            JsonObject p; p["type"] = Json("string");
            JsonArray e; for (const auto& item : plugin.capabilities.forbidden_modes) e.emplace_back(Json(item));
            p["enum"] = Json(std::move(e)); p["default"] = Json(plugin.default_config.forbidden);
            prop("forbidden", Json(std::move(p)));
        }
        {
            JsonObject p; p["type"] = Json("string");
            JsonArray e; for (const auto& item : plugin.capabilities.openings) e.emplace_back(Json(item));
            p["enum"] = Json(std::move(e)); p["default"] = Json(plugin.default_config.opening);
            prop("opening", Json(std::move(p)));
        }
        schema["properties"] = Json(std::move(properties));
        schema["additionalProperties"] = Json(false);
        rule["config_schema"] = Json(std::move(schema));
        rule["default_config"] = parse_canonical_json(plugin.default_config.canonical_json());
        rule["default_config_hash"] = Json(plugin.default_config_hash);
        rule["config_hash_alg"] = Json(std::string(core::kConfigHashAlgorithm));
        rules.emplace_back(std::move(rule));
    }
    data["rules"] = Json(std::move(rules));

    // engines
    JsonArray engine_array;
    for (const auto& engine : engines().list()) {
        JsonObject e;
        const EngineCapabilities& caps_info = engine.capabilities;
        e["engine_id"] = Json(caps_info.engine_id);
        e["engine_version"] = Json(caps_info.engine_version);
        e["api_version"] = Json(std::to_string(caps_info.api_version));
        e["display_name"] = Json(engine.display_name);
        e["description"] = Json(engine.description);
        JsonObject c;
        c["depth_semantics"] = Json(caps_info.depth_semantics);
        c["uses_evaluator"] = Json(caps_info.uses_evaluator);
        c["requires_value"] = Json(caps_info.requires_value);
        c["requires_policy"] = Json(caps_info.requires_policy);
        c["supports_cancel"] = Json(caps_info.supports_cancel);
        c["supports_deadline"] = Json(caps_info.supports_deadline);
        c["supports_progress"] = Json(caps_info.supports_progress);
        c["max_simulations_overshoot_bound"] = Json(caps_info.max_simulations_overshoot_bound);
        c["selection_policy"] = Json(caps_info.selection_policy);
        JsonArray option_list;
        for (const auto& option : caps_info.option_schema) {
            JsonObject o;
            o["name"] = Json(option.name);
            o["type"] = Json(option.type);
            o["description"] = Json(option.description);
            o["default_value"] = Json(option.default_value);
            option_list.emplace_back(std::move(o));
        }
        c["option_schema"] = Json(std::move(option_list));
        c["threads_supported"] = Json(caps_info.threads_supported);
        c["determinism_profile"] = Json(caps_info.determinism_profile);
        e["capabilities"] = Json(std::move(c));
        SearchConfig defaults;
        defaults.schema_version = 1;
        defaults.engine_id = caps_info.engine_id;
        defaults.time_limit_ms = options.limits.default_time_ms;
        defaults.threads = 1;
        defaults.max_candidates = 8;
        e["defaults"] = search_config_json(defaults, false);
        engine_array.emplace_back(std::move(e));
    }
    data["engines"] = Json(std::move(engine_array));

    // models
    JsonArray model_array;
    for (const auto& model : models().list()) {
        JsonObject m;
        m["model_id"] = Json(model.model_id);
        m["model_version"] = Json(model.model_version);
        m["display_name"] = Json(model.display_name);
        m["available"] = Json(model.available);
        if (!model.unavailable_reason.empty()) m["unavailable_reason"] = Json(model.unavailable_reason);
        m["input_encoding_version"] = Json(model.input_encoding_version);
        if (!model.model_sha256.empty()) m["model_sha256"] = Json(model.model_sha256);
        m["format"] = Json(model.format);
        m["backend_id"] = Json(model.backend_id);
        model_array.emplace_back(std::move(m));
    }
    data["models"] = Json(std::move(model_array));

    // difficulties
    JsonArray difficulties;
    for (const auto& preset : options.difficulties) {
        JsonObject d;
        d["difficulty_id"] = Json(preset.difficulty_id);
        d["display_name"] = Json(preset.display_name);
        d["description"] = Json(preset.description);
        d["engine_id"] = Json(preset.engine_id);
        if (preset.model_id.empty()) d["model_id"] = Json(nullptr);
        else d["model_id"] = Json(preset.model_id);
        d["search"] = search_config_json(preset.search, false);
        difficulties.emplace_back(std::move(d));
    }
    data["difficulties"] = Json(std::move(difficulties));

    // default_game
    {
        JsonObject game;
        game["schema_version"] = Json(1);
        game["rule_id"] = Json(options.default_rule_id);
        game["rule_version"] = Json(options.default_rule_version);
        game["rule_config"] = Json(JsonObject{});
        JsonObject players;
        JsonObject black;
        black["type"] = Json("human");
        JsonObject white;
        white["type"] = Json("ai");
        white["difficulty"] = Json(options.default_difficulty);
        players["black"] = Json(std::move(black));
        players["white"] = Json(std::move(white));
        game["players"] = Json(std::move(players));
        game["first_player"] = Json("black");
        JsonObject search;
        search["engine_id"] = Json(kDefaultEngine);
        search["difficulty"] = Json(options.default_difficulty);
        game["search"] = Json(std::move(search));
        data["default_game"] = Json(std::move(game));
    }
    data["limits"] = limits_json();
    data["feature_flags"] = Json(JsonObject{});
    return Json(std::move(data));
}

Json GameService::Impl::build_search_finished_payload(const SearchJob& job, const std::string& outcome,
                                                      const std::string& stop_reason,
                                                      const std::string& cancel_cause,
                                                      const std::optional<ProtocolErrorInfo>& error) const {
    JsonObject payload;
    payload["request_id"] = Json(job.request_id);
    payload["purpose"] = Json(job.purpose);
    payload["state_version"] = Json(job.state_version);
    payload["outcome"] = Json(outcome);
    payload["stop_reason"] = Json(stop_reason);
    if (outcome == "cancelled" && !cancel_cause.empty()) payload["cancel_cause"] = Json(cancel_cause);
    if (job.has_result) {
        const SearchResult& result = job.result;
        if (result.best_move.has_value() && result.best_move->valid_for(job.geometry)) {
            payload["best"] = coord_json(*result.best_move, job.geometry);
        } else {
            payload["best"] = Json(nullptr);
        }
        payload["candidates"] = candidates_json(result.candidates, job.geometry);
        payload["stats"] = stats_json(result.stats, job.identity);
        if (result.root_value.has_value()) payload["root_value"] = Json(static_cast<double>(*result.root_value));
        if (result.pv.has_value() && !result.pv->empty()) {
            JsonArray pv;
            for (const Move& move : *result.pv) pv.emplace_back(coord_json(move, job.geometry));
            payload["pv"] = Json(std::move(pv));
        }
    } else {
        const auto now = std::chrono::steady_clock::now();
        const std::uint64_t elapsed = static_cast<std::uint64_t>(
            std::chrono::duration_cast<std::chrono::milliseconds>(now - job.started).count());
        SearchStats stats;
        stats.elapsed_ms = elapsed;
        stats.simulations = 0;
        stats.nodes = 1;
        stats.depth = 0;
        stats.nps = 0.0;
        stats.threads_effective = 1;
        stats.seed_used = job.config.seed.value_or(0);
        payload["best"] = Json(nullptr);
        payload["candidates"] = Json(JsonArray{});
        payload["stats"] = stats_json(stats, job.identity);
    }
    payload["effective_search"] = job.effective_search_json;
    payload["limits_applied"] = job.limits_applied_json;
    payload["config_hash"] = Json(job.rule_config_hash);
    if (error.has_value()) {
        JsonObject e;
        e["code"] = Json(error->code);
        e["message"] = Json(error->message);
        e["retryable"] = Json(error->retryable);
        if (error->has_details) e["details"] = error->details;
        e["request_id"] = Json(job.request_id);
        e["state_version"] = Json(job.state_version);
        payload["error"] = Json(std::move(e));
    }
    return Json(std::move(payload));
}

// ===========================================================================
// Job lifecycle
// ===========================================================================

namespace {

class ProgressForwarder final : public search::IProgressSink {
public:
    explicit ProgressForwarder(std::function<void(const SearchProgress&)> fn) : fn_(std::move(fn)) {}
    void on_progress(const SearchProgress& progress) override {
        if (fn_) fn_(progress);
    }

private:
    std::function<void(const SearchProgress&)> fn_;
};

void emit_thinking_event(const std::shared_ptr<SearchJob>& job, const SearchProgress& progress) {
    if (job->cancel_flag.load(std::memory_order_relaxed)) return;
    JsonObject payload;
    payload["request_id"] = Json(job->request_id);
    payload["purpose"] = Json(job->purpose);
    payload["state_version"] = Json(job->state_version);
    payload["elapsed_ms"] = Json(progress.stats.elapsed_ms);
    payload["stats"] = stats_json(progress.stats, job->identity);
    payload["candidates"] = candidates_json(progress.candidates, job->geometry);
    if (progress.best_move.has_value() && progress.best_move->valid_for(job->geometry)) {
        payload["best"] = coord_json(*progress.best_move, job->geometry);
    } else {
        payload["best"] = Json(nullptr);
    }
    job->progress_emitted.store(true);
    emit_line(job->conn, event_line("thinking", job->session_id, Json(std::move(payload))));
}

}  // namespace

std::shared_ptr<SearchJob> GameService::Impl::create_job(const std::shared_ptr<ConnectionState>& conn,
                                                         const Session& session, const std::string& purpose,
                                                         ResolvedSearch&& resolved, const SearchRequest&,
                                                         const std::string& rule_config_hash) {
    auto job = std::make_shared<SearchJob>();
    job->request_id = next_request_id.fetch_add(1) + 1;
    job->purpose = purpose;
    job->session_id = session.session_id;
    job->connection_id = conn->connection_id;
    job->started = std::chrono::steady_clock::now();
    job->root = session.game->position();
    job->geometry = job->root.geometry();
    job->rule_config_hash = rule_config_hash;
    job->identity.engine_id = resolved.engine_id;
    job->identity.engine_version = resolved.engine_version;
    job->identity.evaluator_id = resolved.evaluator_id;
    job->identity.evaluator_version = resolved.evaluator_version;
    job->identity.model_id = resolved.model_id;
    job->identity.model_version = resolved.model_version;
    job->identity.model_sha256 = resolved.model_sha256;
    job->identity.fallback_used = resolved.fallback_used;
    job->identity.fallback_reason = resolved.fallback_reason;
    job->config = resolved.config;
    job->max_candidates = resolved.config.max_candidates;
    job->conn = conn;
    job->effective_search_json = search_config_json(resolved.config, true);
    {
        const SearchLimits& limits = service.options().limits;
        JsonObject applied;
        applied["time_limit_ms_max"] = Json(limits.time_ms.max);
        applied["max_simulations_max"] = Json(limits.max_simulations.max);
        applied["max_depth_max"] = Json(limits.max_depth.max);
        applied["threads_max"] = Json(limits.threads.max);
        applied["max_candidates_max"] = Json(limits.max_candidates.max);
        job->limits_applied_json = Json(std::move(applied));
    }
    job->resolved = std::move(resolved);
    return job;
}

void GameService::Impl::launch_worker(std::shared_ptr<Session> session, std::shared_ptr<SearchJob> job) {
    auto worker = std::make_shared<Worker>();
    worker->thread = std::thread([this, worker, session, job] {
        try {
            run_job_engine(session, job);
        } catch (...) {
            std::lock_guard<std::mutex> jl(job->mutex);
            job->has_error = true;
            job->error = SearchError{search::search_error_code::kInternal, "worker exception", false};
            job->engine_done.store(true);
        }
        job->cv.notify_all();
        {
            std::lock_guard<std::mutex> lock(workers_mutex);
            worker->done.store(true);
        }
        workers_cv.notify_all();
    });
    {
        std::lock_guard<std::mutex> lock(workers_mutex);
        workers.push_back(worker);
    }
    workers_cv.notify_all();
}

void GameService::Impl::run_job_engine(const std::shared_ptr<Session>& session, const std::shared_ptr<SearchJob>& job) {
    try {
        std::unique_ptr<search::ISearchEngine> engine = job->resolved.engine.factory();
        if (!engine) {
            job->has_error = true;
            job->error = SearchError{search::search_error_code::kInternal, "engine factory returned null", false};
        } else {
            search::SearchDependencies deps;
            deps.rules = session->ruleset.get();
            deps.evaluator = job->resolved.evaluator.get();
            deps.clock = nullptr;
            JobContextImpl ctx;
            ctx.job = job.get();
            ProgressForwarder sink([job](const SearchProgress& progress) { emit_thinking_event(job, progress); });
            auto result = engine->search(job->root, job->config, deps, ctx, &sink);
            if (result.is_ok()) {
                job->result = std::move(result.value());
                job->has_result = true;
            } else {
                job->error = result.error();
                job->has_error = true;
            }
        }
    } catch (const std::exception& e) {
        job->has_error = true;
        job->error = SearchError{search::search_error_code::kInternal,
                                 std::string("worker exception: ") + e.what(), false};
    } catch (...) {
        job->has_error = true;
        job->error = SearchError{search::search_error_code::kInternal, "worker exception", false};
    }
    {
        std::lock_guard<std::mutex> lock(job->mutex);
        job->engine_done.store(true);
    }
    job->cv.notify_all();
    finalize_natural(session, job);
}

void GameService::Impl::takeover_job(const std::shared_ptr<SearchJob>& job, const std::string& cause) {
    {
        std::lock_guard<std::mutex> lock(job->mutex);
        if (job->cancel_cause.empty()) job->cancel_cause = cause;
        job->command_takes_over = true;
    }
    job->cancel_flag.store(true, std::memory_order_relaxed);
    std::unique_lock<std::mutex> lock(job->mutex);
    job->cv.wait(lock, [&] { return job->engine_done.load(); });
}

std::vector<std::string> GameService::Impl::finalize_cancelled_collect(Session& session,
                                                                       const std::shared_ptr<SearchJob>& job,
                                                                       const std::string& cause,
                                                                       bool emit_ai_state) {
    std::vector<std::string> events;
    {
        std::lock_guard<std::mutex> lock(job->mutex);
        if (job->finalized) return events;
        job->finalized = true;
        if (job->cancel_cause.empty()) job->cancel_cause = cause;
    }
    const std::string final_cause = job->cancel_cause.empty() ? cause : job->cancel_cause;
    if (session.active_job == job) session.active_job.reset();
    Json payload = build_search_finished_payload(*job, "cancelled", "cancelled", final_cause, std::nullopt);
    events.push_back(event_line("search_finished", session.session_id, std::move(payload)));
    if (emit_ai_state && job->purpose == "ai_move") {
        ++session.state_version;
        events.push_back(event_line("state", session.session_id, state_snapshot_locked(session)));
    }
    return events;
}

void GameService::Impl::finalize_natural(const std::shared_ptr<Session>& session,
                                         const std::shared_ptr<SearchJob>& job) {
    std::unique_lock<std::mutex> lock(session->mutex);
    {
        std::lock_guard<std::mutex> jl(job->mutex);
        if (job->command_takes_over || job->finalized) return;
        job->finalized = true;
    }
    if (session->active_job != job) return;
    Session& s = *session;
    if (job->has_error) {
        s.active_job.reset();
        std::string code = map_search_error_code(job->error);
        ProtocolErrorInfo error{code, job->error.message, job->error.retryable, Json(), false,
                                job->request_id, job->state_version};
        Json payload = build_search_finished_payload(*job, "error", "error", "", error);
        emit_line(job->conn, event_line("search_finished", s.session_id, std::move(payload)));
        if (job->purpose == "ai_move") {
            ++s.state_version;
            emit_line(job->conn, event_line("state", s.session_id, state_snapshot_locked(s)));
        }
        return;
    }
    const SearchResult& result = job->result;
    if (job->purpose != "ai_move") {
        s.active_job.reset();
        Json payload = build_search_finished_payload(*job, "completed", stop_reason_string(result.stop_reason), "", std::nullopt);
        emit_line(job->conn, event_line("search_finished", s.session_id, std::move(payload)));
        return;
    }
    // AI move: always re-validate the engine's best move through the ruleset.
    Position before = s.game->position();
    bool valid_best = result.best_move.has_value() && result.best_move->valid_for(before.geometry());
    if (valid_best) {
        auto legal = s.ruleset->is_legal(before, *result.best_move);
        valid_best = legal.is_ok() && legal.value();
    }
    if (valid_best) {
        auto played = s.game->play(*result.best_move);
        valid_best = played.is_ok();
    }
    if (!valid_best) {
        s.active_job.reset();
        ProtocolErrorInfo error{"engine_failed", "engine returned no legal best move", false, Json(), false,
                                job->request_id, job->state_version};
        Json payload = build_search_finished_payload(*job, "error", "error", "", error);
        emit_line(job->conn, event_line("search_finished", s.session_id, std::move(payload)));
        ++s.state_version;
        emit_line(job->conn, event_line("state", s.session_id, state_snapshot_locked(s)));
        return;
    }
    const Player mover = before.side_to_move();
    const std::uint32_t ply = static_cast<std::uint32_t>(s.history.size()) + 1;
    MoveRecordInternal move_record{ply, *result.best_move, mover, "ai", job->request_id};
    {
        JsonArray visits;
        for (const auto& candidate : result.candidates) {
            JsonArray pair;
            pair.emplace_back(Json(candidate.move.index));
            pair.emplace_back(Json(candidate.visits));
            visits.emplace_back(Json(std::move(pair)));
        }
        move_record.has_visits = true;
        move_record.visits = Json(std::move(visits));
        if (result.root_value.has_value()) move_record.root_value = static_cast<double>(*result.root_value);
        move_record.simulations = result.stats.simulations;
        move_record.elapsed_ms = result.stats.elapsed_ms;
    }
    s.history.push_back(std::move(move_record));
    Json stats = stats_json(result.stats, job->identity);
    s.search_records.push_back(SearchRecord{ply, job->request_id, stats, job->identity});
    s.active_job.reset();
    ++s.state_version;
    const core::BoardGeometry geometry = s.ruleset->geometry();
    Json search_finished = build_search_finished_payload(*job, "completed", stop_reason_string(result.stop_reason), "", std::nullopt);
    JsonObject move_payload;
    move_payload["state_version"] = Json(s.state_version);
    move_payload["move"] = coord_json(*result.best_move, geometry);
    {
        JsonObject move = move_payload["move"].as_object();
        move["color"] = Json(core::to_string(mover));
        move["source"] = Json("ai");
        move["request_id"] = Json(job->request_id);
        move_payload["move"] = Json(std::move(move));
    }
    move_payload["stats"] = stats;
    move_payload["candidates"] = candidates_json(result.candidates, geometry);
    emit_line(job->conn, event_line("search_finished", s.session_id, std::move(search_finished)));
    emit_line(job->conn, event_line("move_made", s.session_id, Json(std::move(move_payload))));
    Json state = state_snapshot_locked(s);
    const core::TerminalState terminal = s.ruleset->terminal(s.game->position());
    emit_line(job->conn, event_line("state", s.session_id, state));
    if (terminal.is_terminal()) {
        JsonObject over;
        over["state_version"] = Json(s.state_version);
        over["result"] = game_result_locked(s);
        emit_line(job->conn, event_line("game_over", s.session_id, Json(std::move(over))));
    }
}

void GameService::Impl::silent_finalize_for_disconnect(Session& session) {
    auto job = session.active_job;
    if (!job) return;
    {
        std::lock_guard<std::mutex> jl(job->mutex);
        if (job->cancel_cause.empty()) job->cancel_cause = "shutdown";
        job->command_takes_over = true;
    }
    job->cancel_flag.store(true, std::memory_order_relaxed);
    {
        std::unique_lock<std::mutex> jl(job->mutex);
        job->cv.wait(jl, [&] { return job->engine_done.load(); });
        job->finalized = true;
    }
    session.active_job.reset();
}

bool GameService::Impl::wait_until_idle(int timeout_ms) const {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(std::max(0, timeout_ms));
    for (;;) {
        std::vector<std::shared_ptr<Session>> snapshot;
        {
            std::lock_guard<std::mutex> lock(const_cast<Impl*>(this)->sessions_mutex);
            for (const auto& kv : const_cast<Impl*>(this)->sessions) snapshot.push_back(kv.second);
        }
        bool idle = true;
        for (const auto& session : snapshot) {
            std::lock_guard<std::mutex> lock(session->mutex);
            if (session->active_job) {
                idle = false;
                break;
            }
        }
        if (idle) return true;
        if (std::chrono::steady_clock::now() >= deadline) return false;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
}

// ===========================================================================
// Command handlers
// ===========================================================================

namespace {

CommandResult resolution_error(const ResolutionError& error, std::uint64_t state_version,
                               const std::string& session_id) {
    Json details;
    bool has_details = false;
    if (!error.field.empty()) {
        details = error_details_field(error.field);
        has_details = true;
    }
    return make_error_result(error.code, error.message, error.retryable, details, has_details, std::nullopt,
                             state_version, session_id);
}

bool difficulty_known(const std::vector<DifficultyPreset>& presets, const std::string& id) {
    return find_difficulty(presets, id) != nullptr;
}

bool payload_has_rule_change(const Json& payload) {
    for (const char* key : {"rule_id", "rule_version", "rule_config", "rules", "game", "board_size",
                            "win_length", "forbidden", "opening", "first_player"}) {
        if (payload.find(key) != nullptr) return true;
    }
    return false;
}

}  // namespace

CommandResult GameService::Impl::handle_hello(ConnectionState& conn, const Json& payload) {
    ProtocolErrorInfo error;
    Json data = hello_data_locked(conn, payload, error);
    if (!error.code.empty()) {
        return make_error_result(error.code, error.message, error.retryable, error.details, error.has_details,
                                 std::nullopt, std::nullopt, conn.current_session);
    }
    CommandResult result;
    result.ok = true;
    result.data = std::move(data);
    result.session_id = conn.current_session;
    return result;
}

CommandResult GameService::Impl::handle_new_game(ConnectionState& conn, const Json& payload,
                                                 const std::string& requested_session) {
    const auto& options = service.options();
    const Json* game_spec = payload.find("game");
    if (game_spec == nullptr || !game_spec->is_object()) {
        return make_error_result("invalid_request", "new_game requires object payload.game", false,
                                 error_details_field("game"), true, std::nullopt, std::nullopt, conn.current_session);
    }
    std::string session_id_for_errors = requested_session.empty() ? conn.current_session : requested_session;
    // --- parse GameSpec ---
    const Json* rule_id_json = game_spec->find("rule_id");
    if (rule_id_json == nullptr || !rule_id_json->is_string()) {
        return make_error_result("invalid_request", "game.rule_id is required (string)", false,
                                 error_details_field("rule_id"), true, std::nullopt, std::nullopt,
                                 session_id_for_errors);
    }
    const std::string rule_id = rule_id_json->as_string();
    std::uint32_t rule_version = 0;
    const Json* rule_version_json = game_spec->find("rule_version");
    if (rule_version_json != nullptr) {
        if (!json_u32(*rule_version_json, rule_version)) {
            return make_error_result("invalid_request", "game.rule_version must be a positive integer", false,
                                     error_details_field("rule_version"), true, std::nullopt, std::nullopt,
                                     session_id_for_errors);
        }
    } else {
        for (const auto& plugin : core::RuleRegistry::builtin().list()) {
            if (plugin.rule_id == rule_id && plugin.rule_version > rule_version) rule_version = plugin.rule_version;
        }
    }
    RuleConfig requested_config;
    const Json* rule_config_json = game_spec->find("rule_config");
    if (rule_config_json != nullptr) {
        if (!rule_config_json->is_object()) {
            return make_error_result("invalid_request", "game.rule_config must be an object", false,
                                     error_details_field("rule_config"), true, std::nullopt, std::nullopt,
                                     session_id_for_errors);
        }
        auto parsed = RuleConfig::from_json(rule_config_json->dump());
        if (parsed.is_err()) {
            const RuleError& e = parsed.error();
            Json details;
            bool has = false;
            if (!e.field.empty()) {
                details = error_details_field(e.field);
                has = true;
            }
            return make_error_result("invalid_config", e.message, false, details, has, std::nullopt, std::nullopt,
                                     session_id_for_errors);
        }
        requested_config = parsed.value();
    }
    auto rules_result = core::RuleRegistry::builtin().create_ruleset(rule_id, rule_version, requested_config);
    if (rules_result.is_err()) {
        const RuleError& e = rules_result.error();
        const bool unknown = e.code == core::rule_error_code::kRuleNotFound ||
                             e.code == core::rule_error_code::kRuleVersionUnsupported;
        Json details;
        bool has = false;
        if (!e.field.empty()) {
            details = error_details_field(e.field);
            has = true;
        }
        return make_error_result(unknown ? "unknown_rule" : "invalid_config", e.message, false, details, has,
                                 std::nullopt, std::nullopt, session_id_for_errors);
    }
    std::shared_ptr<const RuleSet> ruleset(std::move(rules_result.value()));
    const RuleInfo rule_info = ruleset->info();
    const core::BoardGeometry geometry = ruleset->geometry();

    // players
    const Json* players_json = game_spec->find("players");
    if (players_json == nullptr || !players_json->is_object()) {
        return make_error_result("invalid_request", "game.players is required (object)", false,
                                 error_details_field("players"), true, std::nullopt, std::nullopt,
                                 session_id_for_errors);
    }
    PlayerConfig players[2];
    for (int i = 0; i < 2; ++i) {
        const char* color = i == 0 ? "black" : "white";
        const Json* player_json_value = players_json->find(color);
        if (player_json_value == nullptr) {
            return make_error_result("invalid_request", std::string("game.players.") + color + " is required", false,
                                     error_details_field(std::string("players.") + color), true, std::nullopt,
                                     std::nullopt, session_id_for_errors);
        }
        std::string message;
        std::string field;
        if (!parse_player_spec(*player_json_value, players[i], message, field)) {
            return make_error_result("invalid_request", message, false, error_details_field(field), true,
                                     std::nullopt, std::nullopt, session_id_for_errors);
        }
        if (players[i].difficulty.has_value() &&
            !difficulty_known(options.difficulties, *players[i].difficulty)) {
            return make_error_result("invalid_config", "unknown difficulty preset: " + *players[i].difficulty,
                                     false, error_details_field("difficulty"), true, std::nullopt, std::nullopt,
                                     session_id_for_errors);
        }
    }
    std::string first_player = rule_info.config.first_player;
    if (const Json* fp = game_spec->find("first_player"); fp != nullptr) {
        if (!fp->is_string()) {
            return make_error_result("invalid_request", "game.first_player must be a color", false,
                                     error_details_field("first_player"), true, std::nullopt, std::nullopt,
                                     session_id_for_errors);
        }
        if (fp->as_string() != first_player) {
            return make_error_result("invalid_config", "unsupported first_player for this rule", false,
                                     error_details_field("first_player"), true, std::nullopt, std::nullopt,
                                     session_id_for_errors);
        }
    }
    bool has_search = false;
    SearchRequest session_search;
    if (const Json* search_json = game_spec->find("search"); search_json != nullptr && !search_json->is_null()) {
        std::string message, field;
        if (!parse_search_request(*search_json, session_search, message, field)) {
            return make_error_result("invalid_request", message, false, error_details_field(field), true,
                                     std::nullopt, std::nullopt, session_id_for_errors);
        }
        const RuleCompatibility compatibility =
            rule_compatibility(rule_info, geometry.action_space_size());
        auto validated = resolve_search(session_search, options.limits, engines(), models(), options.difficulties,
                                        &compatibility);
        if (validated.is_err()) return resolution_error(validated.error(), 0, session_id_for_errors);
        has_search = true;
    }
    std::optional<std::uint64_t> seed;
    if (const Json* seed_json = game_spec->find("seed"); seed_json != nullptr && !seed_json->is_null()) {
        std::uint64_t parsed_seed = 0;
        if (!parse_seed_string(*seed_json, parsed_seed)) {
            return make_error_result("invalid_request", "game.seed must be a uint64 decimal string", false,
                                     error_details_field("seed"), true, std::nullopt, std::nullopt,
                                     session_id_for_errors);
        }
        seed = parsed_seed;
    }

    // Cancel active search of the session being replaced (events before new_game response).
    std::vector<std::string> events_before;
    std::shared_ptr<Session> old_session = find_session_locked(session_id_for_errors, conn.connection_id);
    if (!requested_session.empty() && !old_session) {
        return make_error_result("session_not_found", "session not found: " + requested_session, false, Json(),
                                 false, std::nullopt, std::nullopt, requested_session);
    }
    if (old_session) {
        std::lock_guard<std::mutex> sl(old_session->mutex);
        if (old_session->active_job) {
            auto job = old_session->active_job;
            takeover_job(job, "superseded");
            auto events = finalize_cancelled_collect(*old_session, job, "superseded", false);
            events_before.insert(events_before.end(), events.begin(), events.end());
        }
    }

    auto session = std::make_shared<Session>();
    session->session_id = "s" + std::to_string(next_session_id.fetch_add(1) + 1);
    session->owner_connection = conn.connection_id;
    session->ruleset = ruleset;
    session->rule_info = rule_info;
    session->game = std::make_unique<Game>(*ruleset);
    session->has_game = true;
    session->players[0] = players[0];
    session->players[1] = players[1];
    session->has_session_search = has_search;
    session->session_search = session_search;
    session->seed = seed;
    session->game_id = "game-" + session->session_id;
    session->first_player = first_player;
    session->started_at = std::chrono::system_clock::now();
    session->state_version = 1;
    {
        std::lock_guard<std::mutex> lock(sessions_mutex);
        if (old_session) sessions.erase(old_session->session_id);
        sessions.emplace(session->session_id, session);
    }
    if (old_session) conn.owned_sessions.erase(old_session->session_id);
    conn.owned_sessions.insert(session->session_id);
    conn.current_session = session->session_id;

    CommandResult result;
    result.ok = true;
    result.session_id = session->session_id;
    result.events_before = std::move(events_before);
    Json state = state_snapshot_locked(*session);
    JsonObject data;
    data["state"] = state;
    result.data = Json(std::move(data));
    result.events_after.push_back(event_line("state", session->session_id, state));
    return result;
}

CommandResult GameService::Impl::handle_make_move(ConnectionState& conn, std::shared_ptr<Session> session,
                                                  const Json& payload) {
    std::lock_guard<std::mutex> sl(session->mutex);
    const std::string sid = session->session_id;
    if (!session->has_game) {
        return make_error_result("invalid_request", "no game has been started in this session", false, Json(),
                                 false, std::nullopt, session->state_version, sid);
    }
    const std::string phase = compute_phase_locked(*session);
    if (phase == "game_over") {
        return make_error_result("game_over", "the game is over", false, Json(), false, std::nullopt,
                                 session->state_version, sid);
    }
    if (phase == "ai_thinking") {
        return make_error_result("not_your_turn", "AI is thinking", false, Json(), false, std::nullopt,
                                 session->state_version, sid);
    }
    if (phase != "human_turn") {
        return make_error_result("not_your_turn", "current player is not human", false, Json(), false,
                                 std::nullopt, session->state_version, sid);
    }
    const Json* version_json = payload.find("expected_version");
    std::uint64_t expected = 0;
    if (version_json == nullptr || !json_uint(*version_json, expected)) {
        return make_error_result("invalid_request", "make_move requires expected_version", false,
                                 error_details_field("expected_version"), true, std::nullopt, session->state_version,
                                 sid);
    }
    if (expected != session->state_version) {
        return make_error_result("version_conflict", "expected_version is stale", false,
                                 error_details_version(session->state_version), true, std::nullopt,
                                 session->state_version, sid);
    }
    const core::BoardGeometry geometry = session->ruleset->geometry();
    const Json* x_json = payload.find("x");
    const Json* y_json = payload.find("y");
    std::uint32_t x = 0, y = 0;
    if (x_json == nullptr || y_json == nullptr || !json_u32(*x_json, x) || !json_u32(*y_json, y) ||
        !geometry.in_bounds_xy(x, y)) {
        JsonObject details;
        details["x"] = x_json != nullptr ? *x_json : Json(nullptr);
        details["y"] = y_json != nullptr ? *y_json : Json(nullptr);
        return make_error_result("illegal_move", "move coordinate is out of range", false, Json(std::move(details)),
                                 true, std::nullopt, session->state_version, sid);
    }
    const Move move = Move::from_xy(x, y, geometry);
    const Position position = session->game->position();
    auto legal = session->ruleset->is_legal(position, move);
    if (legal.is_err() || !legal.value()) {
        return make_error_result("illegal_move", "cell is occupied or not a legal move", false, Json(), false,
                                 std::nullopt, session->state_version, sid);
    }
    // A hint/analyze search on this state is superseded by the move.
    std::vector<std::string> events_before;
    if (session->active_job) {
        auto job = session->active_job;
        takeover_job(job, "superseded");
        auto events = finalize_cancelled_collect(*session, job, "superseded", false);
        events_before.insert(events_before.end(), events.begin(), events.end());
    }
    const Player mover = position.side_to_move();
    auto played = session->game->play(move);
    if (played.is_err()) {
        return make_error_result("illegal_move", played.error().message, false, Json(), false, std::nullopt,
                                 session->state_version, sid);
    }
    const std::uint32_t ply = static_cast<std::uint32_t>(session->history.size()) + 1;
    session->history.push_back(MoveRecordInternal{ply, move, mover, "human", std::nullopt});
    ++session->state_version;
    JsonObject move_payload;
    move_payload["state_version"] = Json(session->state_version);
    JsonObject move_json = coord_json(move, geometry).as_object();
    move_json["color"] = Json(core::to_string(mover));
    move_json["source"] = Json("human");
    move_payload["move"] = Json(std::move(move_json));

    CommandResult result;
    result.ok = true;
    result.session_id = sid;
    result.events_before = std::move(events_before);
    JsonObject data;
    data["state_version"] = Json(session->state_version);
    result.data = Json(std::move(data));
    result.events_after.push_back(event_line("move_made", sid, Json(std::move(move_payload))));
    result.events_after.push_back(event_line("state", sid, state_snapshot_locked(*session)));
    if (session->ruleset->terminal(session->game->position()).is_terminal()) {
        JsonObject over;
        over["state_version"] = Json(session->state_version);
        over["result"] = game_result_locked(*session);
        result.events_after.push_back(event_line("game_over", sid, Json(std::move(over))));
    }
    return result;
}

CommandResult GameService::Impl::handle_request_search(ConnectionState& conn, std::shared_ptr<Session> session,
                                                       const Json& payload, const std::string& purpose) {
    const auto& options = service.options();
    std::unique_lock<std::mutex> sl(session->mutex);
    const std::string sid = session->session_id;
    if (!session->has_game) {
        return make_error_result("invalid_request", "no game has been started in this session", false, Json(),
                                 false, std::nullopt, session->state_version, sid);
    }
    if (session->ruleset->terminal(session->game->position()).is_terminal()) {
        return make_error_result("game_over", "the game is over", false, Json(), false, std::nullopt,
                                 session->state_version, sid);
    }
    if (const Json* version_json = payload.find("expected_version"); version_json != nullptr) {
        std::uint64_t expected = 0;
        if (!json_uint(*version_json, expected)) {
            return make_error_result("invalid_request", "expected_version must be a non-negative integer", false,
                                     error_details_field("expected_version"), true, std::nullopt,
                                     session->state_version, sid);
        }
        if (expected != session->state_version) {
            return make_error_result("version_conflict", "expected_version is stale", false,
                                     error_details_version(session->state_version), true, std::nullopt,
                                     session->state_version, sid);
        }
    }
    if (session->active_job) {
        JsonObject details;
        details["active_request_id"] = Json(session->active_job->request_id);
        return make_error_result("search_in_progress", "a search is already active in this session", false,
                                 Json(std::move(details)), true, session->active_job->request_id,
                                 session->state_version, sid);
    }
    SearchRequest command_search;
    bool has_command_search = false;
    if (const Json* search_json = payload.find("search"); search_json != nullptr && !search_json->is_null()) {
        std::string message, field;
        if (!parse_search_request(*search_json, command_search, message, field)) {
            return make_error_result("invalid_request", message, false, error_details_field(field), true,
                                     std::nullopt, session->state_version, sid);
        }
        has_command_search = true;
    }
    if (purpose == "ai_move") {
        const std::string phase = compute_phase_locked(*session);
        if (phase != "ai_turn") {
            const char* message = phase == "ai_thinking" ? "AI is already thinking" : "it is not the AI's turn";
            return make_error_result("not_your_turn", message, false, Json(), false, std::nullopt,
                                     session->state_version, sid);
        }
    }
    const Player side = session->game->position().side_to_move();
    SearchRequest merged;
    if (session->has_session_search) merged = session->session_search;
    if (purpose == "ai_move") {
        const PlayerConfig& player = session->players[player_index(side)];
        if (player.has_search) merged = merge_search_request(merged, player.search);
        if (player.difficulty) merged.difficulty = *player.difficulty;
    }
    if (has_command_search) merged = merge_search_request(merged, command_search);

    const RuleCompatibility compatibility =
        rule_compatibility(session->rule_info, session->ruleset->geometry().action_space_size());
    auto resolved = resolve_search(merged, options.limits, engines(), models(), options.difficulties,
                                   &compatibility);
    if (resolved.is_err()) return resolution_error(resolved.error(), session->state_version, sid);

    auto job = create_job(conn.shared_from_this(), *session, purpose, std::move(resolved.value()), merged,
                          session->rule_info.config_hash);
    if (purpose == "ai_move") {
        ++session->state_version;
        job->state_version = session->state_version;
    } else {
        job->state_version = session->state_version;
    }
    session->active_job = job;
    const std::shared_ptr<Session> session_sp = session;
    const std::shared_ptr<SearchJob> job_sp = job;

    CommandResult result;
    result.ok = true;
    result.session_id = sid;
    JsonObject data;
    data["request_id"] = Json(job->request_id);
    result.data = Json(std::move(data));
    if (purpose == "ai_move") {
        result.events_after.push_back(event_line("state", sid, state_snapshot_locked(*session)));
    }
    result.after_send = [this, session_sp, job_sp] { launch_worker(session_sp, job_sp); };
    return result;
}

CommandResult GameService::Impl::handle_cancel(ConnectionState& conn, std::shared_ptr<Session> session,
                                               const Json& payload) {
    (void)conn;
    std::lock_guard<std::mutex> sl(session->mutex);
    const std::string sid = session->session_id;
    if (!session->active_job) {
        CommandResult result;
        result.ok = true;
        result.session_id = sid;
        JsonObject data;
        data["cancelled"] = Json(false);
        result.data = Json(std::move(data));
        return result;
    }
    std::optional<std::uint64_t> wanted_id;
    if (const Json* id_json = payload.find("request_id"); id_json != nullptr && !id_json->is_null()) {
        std::uint64_t id = 0;
        if (!json_uint(*id_json, id)) {
            return make_error_result("invalid_request", "request_id must be a positive integer", false,
                                     error_details_field("request_id"), true, std::nullopt, session->state_version,
                                     sid);
        }
        wanted_id = id;
    }
    bool all = false;
    if (const Json* all_json = payload.find("all"); all_json != nullptr) {
        if (!all_json->is_bool()) {
            return make_error_result("invalid_request", "all must be a boolean", false,
                                     error_details_field("all"), true, std::nullopt, session->state_version, sid);
        }
        all = all_json->as_bool();
    }
    auto job = session->active_job;
    const bool matches = all || !wanted_id.has_value() || *wanted_id == job->request_id;
    if (!matches) {
        CommandResult result;
        result.ok = true;
        result.session_id = sid;
        JsonObject data;
        data["cancelled"] = Json(false);
        result.data = Json(std::move(data));
        return result;
    }
    takeover_job(job, "user");
    auto events = finalize_cancelled_collect(*session, job, "user", true);
    CommandResult result;
    result.ok = true;
    result.session_id = sid;
    JsonObject data;
    data["cancelled"] = Json(true);
    result.data = Json(std::move(data));
    result.events_after = std::move(events);
    return result;
}

CommandResult GameService::Impl::handle_undo(ConnectionState& conn, std::shared_ptr<Session> session,
                                             const Json& payload) {
    (void)conn;
    std::lock_guard<std::mutex> sl(session->mutex);
    const std::string sid = session->session_id;
    if (!session->has_game) {
        return make_error_result("invalid_request", "no game has been started in this session", false, Json(),
                                 false, std::nullopt, session->state_version, sid);
    }
    std::uint64_t expected = 0;
    const Json* version_json = payload.find("expected_version");
    if (version_json == nullptr || !json_uint(*version_json, expected)) {
        return make_error_result("invalid_request", "undo requires expected_version", false,
                                 error_details_field("expected_version"), true, std::nullopt, session->state_version,
                                 sid);
    }
    if (expected != session->state_version) {
        return make_error_result("version_conflict", "expected_version is stale", false,
                                 error_details_version(session->state_version), true, std::nullopt,
                                 session->state_version, sid);
    }
    std::uint32_t plies = 0;
    bool explicit_plies = false;
    if (const Json* plies_json = payload.find("plies"); plies_json != nullptr && !plies_json->is_null()) {
        if (!json_u32(*plies_json, plies) || plies == 0) {
            return make_error_result("invalid_request", "plies must be a positive integer", false,
                                     error_details_field("plies"), true, std::nullopt, session->state_version, sid);
        }
        explicit_plies = true;
    }
    if (!explicit_plies) {
        // G3 decision: omitted plies undoes the human player's most recent move
        // and everything after it (normally 2 plies: human + AI reply; 1 ply if
        // the AI has not replied yet / both players are human).
        bool found_human = false;
        std::size_t last_human = 0;
        for (std::size_t i = session->history.size(); i-- > 0;) {
            if (session->history[i].source == "human") {
                last_human = i;
                found_human = true;
                break;
            }
        }
        if (!found_human) {
            JsonObject details;
            details["reason"] = Json("no_human_move");
            return make_error_result("invalid_request", "no human move to undo", false, Json(std::move(details)),
                                     true, std::nullopt, session->state_version, sid);
        }
        plies = static_cast<std::uint32_t>(session->history.size() - last_human);
    }
    if (plies > session->history.size()) {
        JsonObject details;
        details["ply_count"] = Json(session->history.size());
        return make_error_result("invalid_request", "plies exceeds the moves played so far", false,
                                 Json(std::move(details)), true, std::nullopt, session->state_version, sid);
    }
    std::vector<std::string> events_before;
    if (session->active_job) {
        auto job = session->active_job;
        takeover_job(job, "superseded");
        auto events = finalize_cancelled_collect(*session, job, "superseded", false);
        events_before.insert(events_before.end(), events.begin(), events.end());
    }
    for (std::uint32_t i = 0; i < plies; ++i) {
        auto undone = session->game->undo();
        if (undone.is_err()) {
            return make_error_result("internal", "undo failed: " + undone.error().message, false, Json(), false,
                                     std::nullopt, session->state_version, sid);
        }
    }
    for (std::uint32_t i = 0; i < plies; ++i) session->history.pop_back();
    const std::uint32_t new_plies = static_cast<std::uint32_t>(session->history.size());
    session->search_records.erase(
        std::remove_if(session->search_records.begin(), session->search_records.end(),
                       [new_plies](const SearchRecord& record) { return record.ply > new_plies; }),
        session->search_records.end());
    ++session->state_version;
    CommandResult result;
    result.ok = true;
    result.session_id = sid;
    result.events_before = std::move(events_before);
    JsonObject data;
    data["applied_plies"] = Json(plies);
    data["state_version"] = Json(session->state_version);
    data["state"] = state_snapshot_locked(*session);
    result.data = Json(std::move(data));
    result.events_after.push_back(event_line("state", sid, state_snapshot_locked(*session)));
    return result;
}

CommandResult GameService::Impl::handle_set_options(ConnectionState& conn, std::shared_ptr<Session> session,
                                                    const Json& payload) {
    (void)conn;
    const auto& options = service.options();
    std::lock_guard<std::mutex> sl(session->mutex);
    const std::string sid = session->session_id;
    if (payload_has_rule_change(payload)) {
        return make_error_result("requires_new_game", "rules/rule_config changes require new_game", false, Json(),
                                 false, std::nullopt, session->state_version, sid);
    }
    if (const Json* version_json = payload.find("expected_version"); version_json != nullptr) {
        std::uint64_t expected = 0;
        if (!json_uint(*version_json, expected)) {
            return make_error_result("invalid_request", "expected_version must be a non-negative integer", false,
                                     error_details_field("expected_version"), true, std::nullopt,
                                     session->state_version, sid);
        }
        if (expected != session->state_version) {
            return make_error_result("version_conflict", "expected_version is stale", false,
                                     error_details_version(session->state_version), true, std::nullopt,
                                     session->state_version, sid);
        }
    }
    // Validate every requested change before mutating the session (all-or-nothing).
    bool has_search = false;
    bool has_merged_search = false;
    SearchRequest merged_search;
    Json effective_search_json;
    if (const Json* search_json = payload.find("search"); search_json != nullptr && !search_json->is_null()) {
        SearchRequest parsed;
        std::string message, field;
        if (!parse_search_request(*search_json, parsed, message, field)) {
            return make_error_result("invalid_request", message, false, error_details_field(field), true,
                                     std::nullopt, session->state_version, sid);
        }
        SearchRequest merged = session->has_session_search ? session->session_search : SearchRequest{};
        merged = merge_search_request(merged, parsed);
        const RuleCompatibility compatibility =
            rule_compatibility(session->rule_info, session->ruleset->geometry().action_space_size());
        auto resolved = resolve_search(merged, options.limits, engines(), models(), options.difficulties,
                                       &compatibility);
        if (resolved.is_err()) return resolution_error(resolved.error(), session->state_version, sid);
        merged_search = merged;
        has_merged_search = true;
        effective_search_json = search_config_json(resolved.value().config, true);
        has_search = true;
    }
    bool has_players = false;
    const Json* players_patch = payload.find("players");
    if (players_patch != nullptr && !players_patch->is_null()) {
        if (!players_patch->is_object()) {
            return make_error_result("invalid_request", "players must be an object", false,
                                     error_details_field("players"), true, std::nullopt, session->state_version,
                                     sid);
        }
        has_players = true;
    }
    if (!has_search && !has_players) {
        CommandResult result;
        result.ok = true;
        result.session_id = sid;
        result.data = Json(JsonObject{});
        return result;
    }
    bool players_changed = false;
    PlayerConfig updated_players[2] = {session->players[0], session->players[1]};
    if (has_players) {
        for (int i = 0; i < 2; ++i) {
            const char* color = i == 0 ? "black" : "white";
            const Json* patch = players_patch->find(color);
            if (patch == nullptr || patch->is_null()) continue;
            if (!patch->is_object()) {
                return make_error_result("invalid_request", std::string("players.") + color + " must be an object",
                                         false, error_details_field(std::string("players.") + color), true,
                                         std::nullopt, session->state_version, sid);
            }
            if (const Json* type = patch->find("type"); type != nullptr && !type->is_null()) {
                if (!type->is_string() || (type->as_string() != "human" && type->as_string() != "ai")) {
                    return make_error_result("invalid_request", "player.type must be human or ai", false,
                                             error_details_field("players.type"), true, std::nullopt,
                                             session->state_version, sid);
                }
                updated_players[i].type = type->as_string();
                players_changed = true;
            }
            if (const Json* difficulty = patch->find("difficulty"); difficulty != nullptr) {
                if (difficulty->is_null()) {
                    updated_players[i].difficulty.reset();
                    players_changed = true;
                } else if (!difficulty->is_string()) {
                    return make_error_result("invalid_request", "player.difficulty must be a string", false,
                                             error_details_field("players.difficulty"), true, std::nullopt,
                                             session->state_version, sid);
                } else {
                    if (!difficulty_known(options.difficulties, difficulty->as_string())) {
                        return make_error_result("invalid_config",
                                                 "unknown difficulty preset: " + difficulty->as_string(), false,
                                                 error_details_field("difficulty"), true, std::nullopt,
                                                 session->state_version, sid);
                    }
                    updated_players[i].difficulty = difficulty->as_string();
                    players_changed = true;
                }
            }
            if (const Json* search = patch->find("search"); search != nullptr && !search->is_null()) {
                SearchRequest parsed;
                std::string message, field;
                if (!parse_search_request(*search, parsed, message, field)) {
                    return make_error_result("invalid_request", message, false, error_details_field(field), true,
                                             std::nullopt, session->state_version, sid);
                }
                SearchRequest base = updated_players[i].has_search ? updated_players[i].search : SearchRequest{};
                updated_players[i].search = merge_search_request(base, parsed);
                updated_players[i].has_search = true;
                players_changed = true;
            }
        }
    }
    std::vector<std::string> events_before;
    if (has_players && players_changed && session->active_job) {
        auto job = session->active_job;
        takeover_job(job, "superseded");
        auto events = finalize_cancelled_collect(*session, job, "superseded", false);
        events_before.insert(events_before.end(), events.begin(), events.end());
    }
    if (has_merged_search) {
        session->session_search = merged_search;
        session->has_session_search = true;
    }
    if (has_players) {
        session->players[0] = updated_players[0];
        session->players[1] = updated_players[1];
    }
    CommandResult result;
    result.ok = true;
    result.session_id = sid;
    result.events_before = std::move(events_before);
    JsonObject data;
    if (has_search) data["search"] = effective_search_json;
    if (has_players) {
        JsonObject players;
        players["black"] = player_json(session->players[0]);
        players["white"] = player_json(session->players[1]);
        data["players"] = Json(std::move(players));
    }
    result.data = Json(std::move(data));
    if (players_changed) {
        ++session->state_version;
        result.events_after.push_back(event_line("state", sid, state_snapshot_locked(*session)));
    }
    return result;
}

CommandResult GameService::Impl::handle_get_state(ConnectionState& conn, std::shared_ptr<Session> session,
                                                  const Json& payload) {
    (void)conn;
    (void)payload;
    std::lock_guard<std::mutex> sl(session->mutex);
    CommandResult result;
    result.ok = true;
    result.session_id = session->session_id;
    JsonObject data;
    data["state"] = state_snapshot_locked(*session);
    result.data = Json(std::move(data));
    return result;
}

CommandResult GameService::Impl::handle_get_legal_moves(ConnectionState& conn, std::shared_ptr<Session> session,
                                                        const Json& payload) {
    (void)conn;
    std::lock_guard<std::mutex> sl(session->mutex);
    const std::string sid = session->session_id;
    if (!session->has_game) {
        return make_error_result("invalid_request", "no game has been started in this session", false, Json(),
                                 false, std::nullopt, session->state_version, sid);
    }
    if (const Json* version_json = payload.find("expected_version"); version_json != nullptr) {
        std::uint64_t expected = 0;
        if (!json_uint(*version_json, expected)) {
            return make_error_result("invalid_request", "expected_version must be a non-negative integer", false,
                                     error_details_field("expected_version"), true, std::nullopt,
                                     session->state_version, sid);
        }
        if (expected != session->state_version) {
            return make_error_result("version_conflict", "expected_version is stale", false,
                                     error_details_version(session->state_version), true, std::nullopt,
                                     session->state_version, sid);
        }
    }
    const core::BoardGeometry geometry = session->ruleset->geometry();
    const Position position = session->game->position();
    JsonArray moves;
    auto legal = session->ruleset->legal_moves(position);
    if (legal.is_ok()) {
        for (const Move& move : legal.value()) moves.emplace_back(coord_json(move, geometry));
    }
    CommandResult result;
    result.ok = true;
    result.session_id = sid;
    JsonObject data;
    data["state_version"] = Json(session->state_version);
    data["side_to_move"] = Json(core::to_string(position.side_to_move()));
    data["moves"] = Json(std::move(moves));
    result.data = Json(std::move(data));
    return result;
}

CommandResult GameService::Impl::handle_get_record(ConnectionState& conn, std::shared_ptr<Session> session,
                                                   const Json& payload) {
    (void)conn;
    (void)payload;
    std::lock_guard<std::mutex> sl(session->mutex);
    const std::string sid = session->session_id;
    if (!session->has_game) {
        return make_error_result("invalid_request", "no game has been started in this session", false, Json(),
                                 false, std::nullopt, session->state_version, sid);
    }
    CommandResult result;
    result.ok = true;
    result.session_id = sid;
    JsonObject data;
    data["record"] = record_locked(*session);
    result.data = Json(std::move(data));
    return result;
}

CommandResult GameService::Impl::handle_unknown(std::shared_ptr<Session> session) {
    return make_error_result("unsupported", "unknown command", false, Json(), false, std::nullopt,
                             session ? std::optional<std::uint64_t>(session->state_version) : std::nullopt,
                             session ? session->session_id : std::string());
}

CommandResult GameService::Impl::dispatch(ConnectionState& conn, const std::string& name, const Json& payload,
                                          const std::string& requested_session) {
    if (name == "hello") return handle_hello(conn, payload);
    if (!conn.hello_done) {
        return make_error_result("not_ready", "hello must complete before other commands", false, Json(), false,
                                 std::nullopt, std::nullopt, conn.current_session);
    }
    if (name == "new_game") return handle_new_game(conn, payload, requested_session);
    const std::string session_id = requested_session.empty() ? conn.current_session : requested_session;
    auto session = find_session_locked(session_id, conn.connection_id);
    if (!session) {
        return make_error_result("session_not_found", "session not found: " + session_id, false, Json(), false,
                                 std::nullopt, std::nullopt, session_id);
    }
    if (name == "make_move") return handle_make_move(conn, session, payload);
    if (name == "request_ai") return handle_request_search(conn, session, payload, "ai_move");
    if (name == "request_hint") return handle_request_search(conn, session, payload, "hint");
    if (name == "analyze") {
        return make_error_result("unsupported", "analyze capability is not enabled in P2", false, Json(), false,
                                 std::nullopt, session->state_version, session->session_id);
    }
    if (name == "cancel") return handle_cancel(conn, session, payload);
    if (name == "undo") return handle_undo(conn, session, payload);
    if (name == "set_options") return handle_set_options(conn, session, payload);
    if (name == "get_state") return handle_get_state(conn, session, payload);
    if (name == "get_legal_moves") return handle_get_legal_moves(conn, session, payload);
    if (name == "get_record") return handle_get_record(conn, session, payload);
    return handle_unknown(session);
}

// ===========================================================================
// GameService / ProtocolConnection public wrappers
// ===========================================================================

GameService::GameService(ServiceOptions options) : options_(std::move(options)) {
    impl_ = std::make_unique<Impl>(*this);
}

GameService::~GameService() = default;

bool GameService::wait_until_idle(int timeout_ms) const {
    return impl_->wait_until_idle(timeout_ms);
}

struct ProtocolConnection::Impl {
    std::shared_ptr<ConnectionState> state;
};

ProtocolConnection::ProtocolConnection(GameService& service, LineSink sink, std::string connection_id) {
    impl_ = std::make_unique<Impl>();
    impl_->state = std::make_shared<ConnectionState>();
    impl_->state->service = &service;
    impl_->state->sink = std::move(sink);
    impl_->state->connection_id = connection_id.empty()
                                      ? "c" + std::to_string(service.impl().next_connection_id.fetch_add(1) + 1)
                                      : std::move(connection_id);
}

ProtocolConnection::~ProtocolConnection() {
    try {
        on_disconnect();
    } catch (...) {
    }
}

const std::string& ProtocolConnection::connection_id() const noexcept {
    return impl_->state->connection_id;
}

void ProtocolConnection::handle_line(std::string_view line) {
    auto& state = *impl_->state;
    std::lock_guard<std::mutex> lock(state.mutex);
    GameService& service = *state.service;
    auto& impl = service.impl();

    Json root;
    std::string parse_error;
    if (!Json::parse(line, root, parse_error) || !root.is_object()) {
        JsonObject error;
        error["code"] = Json("parse_error");
        error["message"] = Json("malformed JSON envelope: " + parse_error);
        error["retryable"] = Json(false);
        emit_line(impl_->state, event_line("error", "", Json(std::move(error))));
        return;
    }
    const Json* kind = root.find("kind");
    if (kind == nullptr || !kind->is_string()) {
        JsonObject error;
        error["code"] = Json("invalid_request");
        error["message"] = Json("envelope.kind is required");
        error["retryable"] = Json(false);
        emit_line(impl_->state, event_line("error", "", Json(std::move(error))));
        return;
    }
    if (kind->as_string() != "cmd") return;  // servers ignore non-command envelopes
    const Json* id_json = root.find("id");
    const Json* name_json = root.find("name");
    const Json* payload_json = root.find("payload");
    std::uint64_t id = 0;
    const bool id_ok = id_json != nullptr && json_uint(*id_json, id) && id > 0;
    if (!id_ok || name_json == nullptr || !name_json->is_string() || payload_json == nullptr ||
        !payload_json->is_object()) {
        JsonObject error;
        error["code"] = Json("invalid_request");
        error["message"] = Json("envelope requires positive integer id, string name, object payload");
        error["retryable"] = Json(false);
        emit_line(impl_->state, event_line("error", "", Json(std::move(error))));
        return;
    }
    const std::string name = name_json->as_string();
    auto send_error = [&](const std::string& code, const std::string& message, Json details = Json(),
                          bool has_details = false) {
        JsonObject resp;
        resp["v"] = Json(1);
        resp["kind"] = Json("resp");
        resp["id"] = Json(id);
        resp["name"] = Json(name);
        if (!state.current_session.empty()) resp["session"] = Json(state.current_session);
        JsonObject payload;
        payload["ok"] = Json(false);
        JsonObject error;
        error["code"] = Json(code);
        error["message"] = Json(message);
        error["retryable"] = Json(false);
        if (has_details) error["details"] = std::move(details);
        payload["error"] = Json(std::move(error));
        resp["payload"] = Json(std::move(payload));
        emit_line(impl_->state, Json(std::move(resp)).dump());
    };
    const Json* version_json = root.find("v");
    std::uint64_t protocol_major = 0;
    if (version_json == nullptr || !json_uint(*version_json, protocol_major) || protocol_major != 1) {
        JsonObject details;
        JsonArray supported;
        supported.emplace_back(Json("1.0"));
        details["supported_versions"] = Json(std::move(supported));
        send_error("unsupported", "unsupported protocol major version", Json(std::move(details)), true);
        return;
    }
    std::string requested_session;
    if (const Json* session_json = root.find("session"); session_json != nullptr && !session_json->is_null()) {
        if (!session_json->is_string()) {
            send_error("invalid_request", "envelope.session must be a string");
            return;
        }
        requested_session = session_json->as_string();
    }
    CommandResult result = impl.dispatch(state, name, *payload_json, requested_session);
    JsonObject resp;
    resp["v"] = Json(1);
    resp["kind"] = Json("resp");
    resp["id"] = Json(id);
    resp["name"] = Json(name);
    const std::string session_field = result.session_id.empty() ? state.current_session : result.session_id;
    if (!session_field.empty()) resp["session"] = Json(session_field);
    JsonObject resp_payload;
    if (result.ok) {
        resp_payload["ok"] = Json(true);
        resp_payload["data"] = result.data.is_null() ? Json(JsonObject{}) : result.data;
    } else {
        resp_payload["ok"] = Json(false);
        JsonObject error;
        error["code"] = Json(result.error.code);
        error["message"] = Json(result.error.message);
        error["retryable"] = Json(result.error.retryable);
        if (result.error.has_details) error["details"] = result.error.details;
        if (result.error.request_id) error["request_id"] = Json(*result.error.request_id);
        if (result.error.state_version) error["state_version"] = Json(*result.error.state_version);
        resp_payload["error"] = Json(std::move(error));
    }
    resp["payload"] = Json(std::move(resp_payload));
    for (const auto& event : result.events_before) emit_line(impl_->state, event);
    emit_line(impl_->state, Json(std::move(resp)).dump());
    for (const auto& event : result.events_after) emit_line(impl_->state, event);
    if (result.after_send) {
        try {
            result.after_send();
        } catch (...) {
        }
    }
}

void ProtocolConnection::on_disconnect() {
    auto& state = *impl_->state;
    std::lock_guard<std::mutex> lock(state.mutex);
    if (state.service == nullptr) return;
    auto& impl = state.service->impl();
    for (const auto& sid : state.owned_sessions) {
        auto session = impl.find_session_locked(sid, state.connection_id);
        if (session) {
            std::lock_guard<std::mutex> sl(session->mutex);
            impl.silent_finalize_for_disconnect(*session);
        }
        impl.remove_session(sid);
    }
    state.owned_sessions.clear();
    state.current_session.clear();
    state.hello_done = false;
}

}  // namespace five::service
