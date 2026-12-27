#pragma once

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <initializer_list>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "core/json.hpp"
#include "five/service/game_service.hpp"

namespace five::test {

using Json = five::core::detail::Json;
using JsonObject = Json::Object;
using JsonArray = Json::Array;

inline Json obj(std::initializer_list<std::pair<const std::string, Json>> items) {
    JsonObject o;
    for (const auto& kv : items) o.emplace(kv.first, kv.second);
    return Json(std::move(o));
}

inline Json arr(std::initializer_list<Json> items) {
    JsonArray a(items);
    return Json(std::move(a));
}

inline const Json* find(const Json& j, const std::string& key) {
    return j.is_object() ? j.find(key) : nullptr;
}

inline const Json& field(const Json& j, const std::string& key) {
    const Json* p = find(j, key);
    if (p == nullptr) throw std::runtime_error("missing JSON field: " + key);
    return *p;
}

inline bool has(const Json& j, const std::string& key) { return find(j, key) != nullptr; }

inline std::string str(const Json& j, const std::string& key) { return field(j, key).as_string(); }

inline bool boolean(const Json& j, const std::string& key) { return field(j, key).as_bool(); }

inline std::uint64_t u64(const Json& j, const std::string& key) {
    const Json& v = field(j, key);
    if (!v.is_integer()) throw std::runtime_error("not an integer field: " + key);
    if (v.is_signed_integer()) {
        const std::int64_t s = v.as_int64();
        if (s < 0) throw std::runtime_error("negative integer field: " + key);
        return static_cast<std::uint64_t>(s);
    }
    return v.as_uint64();
}

inline int failures = 0;

}  // namespace five::test

#define FIVE_CHECK(cond)                                                                  \
    do {                                                                                  \
        if (!(cond)) {                                                                    \
            std::fprintf(stderr, "CHECK FAILED: %s  (%s:%d)\n", #cond, __FILE__, __LINE__); \
            ++five::test::failures;                                                       \
        }                                                                                 \
    } while (0)

namespace five::test {

struct Inbox {
    mutable std::mutex mutex;
    mutable std::condition_variable cv;
    std::vector<Json> lines;

    void push(const std::string& line) {
        Json j;
        std::string error;
        if (!Json::parse(line, j, error)) return;
        {
            std::lock_guard<std::mutex> lock(mutex);
            lines.push_back(std::move(j));
        }
        cv.notify_all();
    }
    std::size_t size() const {
        std::lock_guard<std::mutex> lock(mutex);
        return lines.size();
    }
    Json at(std::size_t index) const {
        std::lock_guard<std::mutex> lock(mutex);
        return lines.at(index);
    }
    std::vector<Json> snapshot() const {
        std::lock_guard<std::mutex> lock(mutex);
        return lines;
    }
    void clear() {
        std::lock_guard<std::mutex> lock(mutex);
        lines.clear();
    }
    // Waits until predicate(seq, line) is true; returns true and sets index/out.
    template <class Pred>
    bool wait(Pred pred, std::size_t* index, Json* out, int timeout_ms) const {
        std::unique_lock<std::mutex> lock(mutex);
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
        for (;;) {
            for (std::size_t i = 0; i < lines.size(); ++i) {
                if (pred(i, lines[i])) {
                    if (index != nullptr) *index = i;
                    if (out != nullptr) *out = lines[i];
                    return true;
                }
            }
            if (cv.wait_until(lock, deadline) == std::cv_status::timeout) {
                for (std::size_t i = 0; i < lines.size(); ++i) {
                    if (pred(i, lines[i])) {
                        if (index != nullptr) *index = i;
                        if (out != nullptr) *out = lines[i];
                        return true;
                    }
                }
                return false;
            }
        }
    }
};

class Client {
public:
    Client(five::service::GameService& service, std::string connection_id = "", std::string client_name = "five-p2-test")
        : client_name_(std::move(client_name)) {
        auto sink = [this](const std::string& line) { inbox.push(line); };
        conn = std::make_unique<five::service::ProtocolConnection>(service, sink, std::move(connection_id));
    }
    ~Client() {
        if (conn) conn->on_disconnect();
    }
    Client(const Client&) = delete;
    Client& operator=(const Client&) = delete;

    std::size_t mark() const { return inbox.size(); }
    void send_line(const std::string& line) { conn->handle_line(line); }
    void send(std::uint64_t id, const std::string& name, Json payload, const std::string& session = "") {
        JsonObject envelope;
        envelope["v"] = Json(1);
        envelope["kind"] = Json("cmd");
        envelope["id"] = Json(id);
        envelope["name"] = Json(name);
        if (!session.empty()) envelope["session"] = Json(session);
        envelope["payload"] = std::move(payload);
        conn->handle_line(Json(std::move(envelope)).dump());
    }
    Json wait_resp(std::uint64_t id, std::size_t* seq = nullptr, int timeout_ms = 10000) const {
        Json found;
        std::size_t index = 0;
        bool ok = inbox.wait(
            [id](std::size_t, const Json& j) {
                if (str(j, "kind") != "resp") return false;
                const Json* idv = find(j, "id");
                return idv != nullptr && idv->is_integer() && !idv->is_signed_integer() && idv->as_uint64() == id;
            },
            &index, &found, timeout_ms);
        if (!ok) throw std::runtime_error("timeout waiting for resp id " + std::to_string(id));
        if (seq != nullptr) *seq = index;
        return found;
    }
    Json request(std::uint64_t id, const std::string& name, Json payload, const std::string& session = "",
                 int timeout_ms = 10000) {
        const std::size_t before = mark();
        send(id, name, std::move(payload), session);
        Json resp;
        std::size_t seq = 0;
        resp = wait_resp(id, &seq, timeout_ms);
        if (seq < before) throw std::runtime_error("response seq before request mark");
        return resp;
    }
    bool wait_event_after(const std::string& name, std::size_t after_seq, Json* out,
                          std::size_t* seq = nullptr, int timeout_ms = 10000) const {
        return inbox.wait(
            [&](std::size_t i, const Json& j) {
                return i >= after_seq && str(j, "kind") == "evt" && str(j, "name") == name;
            },
            seq, out, timeout_ms);
    }
    bool wait_any_event_after(const std::string& name, std::size_t after_seq, Json* out,
                              std::size_t* seq = nullptr, int timeout_ms = 10000) const {
        return inbox.wait(
            [&](std::size_t i, const Json& j) {
                return i > after_seq && str(j, "kind") == "evt" && str(j, "name") == name;
            },
            seq, out, timeout_ms);
    }
    Json hello(std::uint64_t id = 1, const std::string& version = "1.0",
               Json capabilities = Json()) {
        if (capabilities.is_null()) {
            capabilities = arr({Json("thinking_candidates"), Json("search_stats"), Json("legal_moves"),
                                Json("winning_cells"), Json("undo"), Json("hint"), Json("record"),
                                Json("set_options_search")});
        }
        JsonObject client;
        client["name"] = Json(client_name_);
        client["version"] = Json("0.1.0");
        JsonObject payload;
        payload["protocol_version"] = Json(version);
        payload["client"] = Json(std::move(client));
        payload["capabilities"] = std::move(capabilities);
        return request(id, "hello", Json(std::move(payload)));
    }

    Inbox inbox;
    std::unique_ptr<five::service::ProtocolConnection> conn;
    std::string client_name_;
};

inline bool resp_ok(const Json& resp) {
    const Json* payload = find(resp, "payload");
    if (payload == nullptr) return false;
    const Json* ok = payload->find("ok");
    return ok != nullptr && ok->is_bool() && ok->as_bool();
}

inline Json resp_data(const Json& resp) {
    if (!resp_ok(resp)) throw std::runtime_error("expected ok response");
    return field(field(resp, "payload"), "data");
}

inline Json resp_error(const Json& resp) {
    const Json* payload = find(resp, "payload");
    if (payload == nullptr) throw std::runtime_error("resp has no payload");
    return field(*payload, "error");
}

inline std::string error_code(const Json& resp) { return str(resp_error(resp), "code"); }

inline Json default_players(bool white_ai = true) {
    JsonObject black;
    black["type"] = Json("human");
    JsonObject white;
    white["type"] = Json(white_ai ? "ai" : "human");
    if (white_ai) white["difficulty"] = Json("easy");
    JsonObject players;
    players["black"] = Json(std::move(black));
    players["white"] = Json(std::move(white));
    return Json(std::move(players));
}

inline Json make_game_spec(bool white_ai = true, Json search = Json(), Json extra_players = Json()) {
    JsonObject game;
    game["rule_id"] = Json("freestyle-gomoku");
    game["rule_version"] = Json(1);
    game["rule_config"] = Json(JsonObject{});
    Json players = default_players(white_ai);
    if (!extra_players.is_null() && extra_players.is_object()) {
        for (const auto& kv : extra_players.as_object()) players.as_object()[kv.first] = kv.second;
    }
    game["players"] = std::move(players);
    game["first_player"] = Json("black");
    if (!search.is_null()) game["search"] = std::move(search);
    return Json(std::move(game));
}

}  // namespace five::test
