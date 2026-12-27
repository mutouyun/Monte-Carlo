// P2 in-process protocol/service contract tests (protocol v1 over
// ProtocolConnection; no sockets/processes needed).
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include "five/service/game_service.hpp"
#include "p2_test_client.hpp"

using namespace five;
using five::test::Json;
using five::test::JsonArray;
using five::test::JsonObject;

namespace {

const std::vector<std::string> kAllCaps = {"thinking_candidates", "search_stats", "legal_moves", "winning_cells",
                                           "undo", "hint", "record", "set_options_search"};

Json event_payload(const Json& event) { return test::field(event, "payload"); }

Json event_payload_field(const Json& event, const std::string& key) {
    return test::field(test::field(event, "payload"), key);
}

bool is_event(const Json& line, const std::string& name) {
    return test::str(line, "kind") == "evt" && test::str(line, "name") == name;
}

Json search_obj(std::initializer_list<std::pair<const std::string, Json>> items) {
    return test::obj(items);
}

struct NewGame {
    Json resp;
    std::string session;
    std::uint64_t version = 0;
};

NewGame new_game(test::Client& client, std::uint64_t id, bool white_ai, Json search = Json(), Json extra_players = Json(),
                 std::uint64_t rule_version = 1, Json rule_config = Json(), bool include_unknown = false) {
    JsonObject game;
    game["rule_id"] = Json("freestyle-gomoku");
    if (rule_version != 0) game["rule_version"] = Json(rule_version);
    game["rule_config"] = rule_config.is_null() ? Json(Json::Object{}) : rule_config;
    Json players = test::default_players(white_ai);
    if (!extra_players.is_null()) {
        for (const auto& kv : extra_players.as_object()) players.as_object()[kv.first] = kv.second;
    }
    game["players"] = std::move(players);
    game["first_player"] = Json("black");
    if (!search.is_null()) game["search"] = std::move(search);
    if (include_unknown) game["future_field"] = Json("ignored");
    JsonObject payload;
    payload["game"] = Json(std::move(game));
    if (include_unknown) payload["future_top_level"] = Json(true);
    NewGame out;
    out.resp = client.request(id, "new_game", Json(std::move(payload)));
    if (test::resp_ok(out.resp)) {
        const Json state = test::field(test::resp_data(out.resp), "state");
        out.session = test::str(state, "session");
        out.version = test::u64(state, "state_version");
    }
    return out;
}

Json make_move(test::Client& client, std::uint64_t id, const std::string& session, unsigned x, unsigned y,
               std::uint64_t expected) {
    JsonObject payload;
    payload["x"] = Json(x);
    payload["y"] = Json(y);
    payload["expected_version"] = Json(expected);
    return client.request(id, "make_move", Json(std::move(payload)), session);
}

Json get_state(test::Client& client, std::uint64_t id, const std::string& session = "") {
    return client.request(id, "get_state", Json(Json::Object{}), session);
}

Json state_of(const Json& resp) { return test::field(test::resp_data(resp), "state"); }

void test_handshake_and_envelopes() {
    service::GameService service;
    test::Client client(service);
    // Before hello: known commands return not_ready.
    Json resp = get_state(client, 1);
    FIVE_CHECK(!test::resp_ok(resp) && test::error_code(resp) == "not_ready");
    resp = client.request(2, "unknown_cmd", Json(Json::Object{}));
    FIVE_CHECK(!test::resp_ok(resp) && test::error_code(resp) == "not_ready");

    // Bad protocol major version.
    test::Client bad(service);
    resp = bad.hello(1, "2.0");
    FIVE_CHECK(!test::resp_ok(resp) && test::error_code(resp) == "unsupported");
    {
        const Json error = test::resp_error(resp);
        FIVE_CHECK(test::has(error, "details"));
        const Json versions = test::field(test::field(error, "details"), "supported_versions");
        FIVE_CHECK(versions.is_array() && versions.as_array().size() == 1 &&
                   versions.as_array()[0].as_string() == "1.0");
    }
    // Bad hello payload.
    resp = bad.request(2, "hello", test::obj({{"protocol_version", Json("1.0")}}));
    FIVE_CHECK(!test::resp_ok(resp) && test::error_code(resp) == "invalid_request");
    // Same-major version negotiates to server's 1.0 and accepts after prior failure.
    resp = bad.hello(3, "1.9");
    FIVE_CHECK(test::resp_ok(resp));
    FIVE_CHECK(test::str(test::resp_data(resp), "protocol_version") == "1.0");

    // Capability negotiation: intersection only; unknown client caps are ignored.
    test::Client neg(service);
    Json caps = test::arr({Json("thinking_candidates"), Json("search_stats"), Json("legal_moves"),
                           Json("winning_cells"), Json("hint"), Json("record"), Json("set_options_search"),
                           Json("future_capability")});
    JsonObject hello_payload;
    JsonObject cli;
    cli["name"] = Json("neg");
    cli["version"] = Json("1.0");
    hello_payload["protocol_version"] = Json("1.0");
    hello_payload["client"] = Json(std::move(cli));
    hello_payload["capabilities"] = caps;
    hello_payload["unknown_top_field"] = Json(123);
    {
        JsonObject future;
        future["x"] = Json(1);
        hello_payload["future"] = Json(std::move(future));
    }
    resp = neg.request(1, "hello", Json(std::move(hello_payload)));
    FIVE_CHECK(test::resp_ok(resp));
    const Json data = test::resp_data(resp);
    {
        const Json negotiated = test::field(data, "capabilities");
        std::vector<std::string> names;
        for (const Json& item : negotiated.as_array()) names.push_back(item.as_string());
        const std::vector<std::string> expected = {"thinking_candidates", "search_stats", "legal_moves",
                                                   "winning_cells", "hint", "record", "set_options_search"};
        FIVE_CHECK(names == expected);
    }
    FIVE_CHECK(test::str(data, "protocol_version") == "1.0");
    FIVE_CHECK(test::str(test::field(data, "server"), "name") == "five");
    FIVE_CHECK(test::find(test::field(data, "server"), "version") != nullptr);
    FIVE_CHECK(test::find(data, "rules") != nullptr && test::field(data, "rules").as_array().size() >= 1);
    {
        const Json& rules = test::field(data, "rules");
        const Json& rule = rules.as_array()[0];
        FIVE_CHECK(test::str(rule, "rule_id") == "freestyle-gomoku");
        FIVE_CHECK(test::u64(rule, "rule_version") == 1);
        FIVE_CHECK(test::find(rule, "config_schema") != nullptr);
        FIVE_CHECK(test::find(test::field(rule, "config_schema"), "properties") != nullptr);
        FIVE_CHECK(test::find(rule, "default_config") != nullptr);
        FIVE_CHECK(test::has(rule, "default_config_hash"));
        FIVE_CHECK(test::has(rule, "config_hash_alg"));
    }
    {
        const Json& engines = test::field(data, "engines");
        bool found = false;
        for (const Json& engine : engines.as_array()) {
            if (test::str(engine, "engine_id") == "classic-mcts") {
                found = true;
                FIVE_CHECK(test::str(engine, "engine_version") == "1.0.0");
                FIVE_CHECK(test::field(engine, "api_version").is_string());
                FIVE_CHECK(test::str(engine, "api_version") == "1");
                FIVE_CHECK(test::find(engine, "capabilities") != nullptr);
                FIVE_CHECK(test::str(test::field(engine, "capabilities"), "depth_semantics") == "upper_bound");
                FIVE_CHECK(test::has(engine, "defaults"));
            }
        }
        FIVE_CHECK(found);
    }
    {
        const Json& models = test::field(data, "models");
        bool has_uniform = false, has_preview = false;
        for (const Json& model : models.as_array()) {
            if (test::str(model, "model_id") == "uniform-v1") {
                has_uniform = true;
                FIVE_CHECK(test::boolean(model, "available"));
            }
            if (test::str(model, "model_id") == "nn-preview") {
                has_preview = true;
                FIVE_CHECK(!test::boolean(model, "available"));
                FIVE_CHECK(test::str(model, "unavailable_reason") == "model_not_found");
            }
        }
        FIVE_CHECK(has_uniform && has_preview);
    }
    {
        const Json& difficulties = test::field(data, "difficulties");
        std::set<std::string> ids;
        for (const Json& difficulty : difficulties.as_array()) ids.insert(test::str(difficulty, "difficulty_id"));
        FIVE_CHECK(ids.count("easy") && ids.count("medium") && ids.count("hard"));
    }
    FIVE_CHECK(test::str(test::field(data, "default_game"), "rule_id") == "freestyle-gomoku");
    {
        const Json limits = test::field(data, "limits");
        FIVE_CHECK(test::u64(test::field(limits, "time_ms"), "default") == 1000);
        FIVE_CHECK(test::u64(test::field(limits, "time_ms"), "max") == 60000);
        FIVE_CHECK(test::u64(test::field(limits, "max_simulations"), "max") == 5000000);
    }
    FIVE_CHECK(test::u64(test::field(data, "session"), "state_version") == 0);
    const std::string hello_session = test::str(test::field(data, "session"), "session_id");

    // Waiting state before new_game.
    resp = get_state(neg, 2);
    FIVE_CHECK(test::resp_ok(resp));
    {
        const Json state = state_of(resp);
        FIVE_CHECK(test::str(state, "phase") == "waiting");
        FIVE_CHECK(test::u64(state, "state_version") == 0);
        FIVE_CHECK(test::str(state, "session") == hello_session);
        FIVE_CHECK(test::field(state, "cells").as_array().size() == 225);
        FIVE_CHECK(test::field(state, "legal_moves").as_array().empty());
        FIVE_CHECK(test::field(state, "move_history").as_array().empty());
        FIVE_CHECK(test::field(state, "result").is_null());
        FIVE_CHECK(test::field(state, "active_request_id").is_null());
    }
    resp = neg.request(3, "get_record", Json(Json::Object{}));
    FIVE_CHECK(!test::resp_ok(resp) && test::error_code(resp) == "invalid_request");
    resp = make_move(neg, 4, "", 7, 7, 0);
    FIVE_CHECK(!test::resp_ok(resp) && test::error_code(resp) == "invalid_request");
    resp = neg.request(5, "request_ai", Json(Json::Object{}));
    FIVE_CHECK(!test::resp_ok(resp) && test::error_code(resp) == "invalid_request");

    // Malformed JSON -> parse_error event, connection stays usable.
    {
        const std::size_t seq_before = neg.mark();
        neg.send_line("{definitely not json");
        Json err;
        std::size_t seq = 0;
        bool found = neg.inbox.wait(
            [&](std::size_t i, const Json& j) {
                return i >= seq_before && test::str(j, "kind") == "evt" && test::str(j, "name") == "error";
            },
            &seq, &err, 3000);
        FIVE_CHECK(found);
        if (found) {
            FIVE_CHECK(test::str(test::field(err, "payload"), "code") == "parse_error");
            FIVE_CHECK(!test::boolean(test::field(err, "payload"), "retryable"));
        }
    }
    // Unknown command after hello.
    resp = neg.request(6, "bogus_command", Json(Json::Object{}));
    FIVE_CHECK(!test::resp_ok(resp) && test::error_code(resp) == "unsupported");
    // Wrong protocol major in a command envelope -> resp unsupported.
    {
        neg.send_line(R"({"v":2,"kind":"cmd","id":7,"name":"get_state","payload":{}})");
        Json bad_resp = neg.wait_resp(7);
        FIVE_CHECK(!test::resp_ok(bad_resp) && test::error_code(bad_resp) == "unsupported");
        FIVE_CHECK(test::find(test::field(test::resp_error(bad_resp), "details"), "supported_versions") != nullptr);
    }
    // Missing id -> envelope invalid_request event, no response.
    {
        const std::size_t seq_before = neg.mark();
        neg.send_line(R"({"v":1,"kind":"cmd","name":"get_state","payload":{}})");
        Json err;
        bool found = neg.inbox.wait(
            [&](std::size_t i, const Json& j) {
                return i >= seq_before && test::str(j, "kind") == "evt" && test::str(j, "name") == "error";
            },
            nullptr, &err, 3000);
        FIVE_CHECK(found);
        if (found) FIVE_CHECK(test::str(test::field(err, "payload"), "code") == "invalid_request");
    }
    // Non-cmd kind is ignored by the server.
    {
        const std::size_t before = neg.mark();
        neg.send_line(R"({"v":1,"kind":"evt","name":"state","payload":{}})");
        std::this_thread::sleep_for(std::chrono::milliseconds(30));
        FIVE_CHECK(neg.mark() == before);
    }
    // Unknown fields inside command payload are ignored.
    JsonObject extra;
    extra["unknown_nested"] = Json(test::obj({{"a", Json(1)}}));
    resp = neg.request(8, "get_state", Json(std::move(extra)));
    FIVE_CHECK(test::resp_ok(resp));
    FIVE_CHECK(test::str(state_of(resp), "phase") == "waiting");
}

void test_new_game_move_undo_record() {
    service::GameService service;
    test::Client client(service);
    FIVE_CHECK(test::resp_ok(client.hello()));
    const std::string waiting_session = test::str(test::field(test::resp_data(client.wait_resp(1)), "session"), "session_id");
    const std::size_t mark_new_game = client.mark();
    NewGame ng = new_game(client, 2, false, Json(), Json(), 1, test::obj({{"board_size", Json(15)}}), true);
    FIVE_CHECK(test::resp_ok(ng.resp));
    FIVE_CHECK(ng.version == 1);
    FIVE_CHECK(ng.session != waiting_session);
    FIVE_CHECK(test::str(test::field(test::resp_data(ng.resp), "state"), "phase") == "human_turn");
    {
        const Json state = state_of(ng.resp);
        FIVE_CHECK(test::str(test::field(test::field(state, "players"), "white"), "type") == "human");
        FIVE_CHECK(test::field(state, "legal_moves").as_array().size() == 225);
        FIVE_CHECK(test::u64(state, "move_count") == 0);
        FIVE_CHECK(test::u64(test::field(state, "geometry"), "size") == 15);
    }
    // Ordering: new_game resp comes before the state event (same state_version 1).
    {
        Json state_event;
        std::size_t seq = 0;
        FIVE_CHECK(client.wait_event_after("state", mark_new_game, &state_event, &seq));
        FIVE_CHECK(seq > mark_new_game);
        std::size_t resp_seq = 0;
        client.wait_resp(2, &resp_seq);
        FIVE_CHECK(seq > resp_seq);
        FIVE_CHECK(test::str(state_event, "session") == ng.session);
        FIVE_CHECK(test::u64(test::field(state_event, "payload"), "state_version") == 1);
    }
    // Old hello waiting session is gone (new_game creates a fresh session).
    {
        Json resp = get_state(client, 3, waiting_session);
        FIVE_CHECK(!test::resp_ok(resp) && test::error_code(resp) == "session_not_found");
    }
    // legal moves
    {
        Json resp = client.request(4, "get_legal_moves", Json(test::obj({{"expected_version", Json(1)}})), ng.session);
        FIVE_CHECK(test::resp_ok(resp));
        const Json data = test::resp_data(resp);
        FIVE_CHECK(test::u64(data, "state_version") == 1);
        FIVE_CHECK(test::str(data, "side_to_move") == "black");
        FIVE_CHECK(test::field(data, "moves").as_array().size() == 225);
        const Json moves = test::field(data, "moves");
        std::set<std::pair<int, int>> seen;
        for (const Json& move : moves.as_array()) {
            seen.insert({static_cast<int>(test::u64(move, "x")), static_cast<int>(test::u64(move, "y"))});
        }
        FIVE_CHECK(seen.size() == 225 && seen.count({7, 7}) == 1);
    }
    // First move black (7,7).
    {
        const std::size_t mark = client.mark();
        Json resp = make_move(client, 5, ng.session, 7, 7, 1);
        FIVE_CHECK(test::resp_ok(resp));
        FIVE_CHECK(test::u64(test::resp_data(resp), "state_version") == 2);
        Json moved, state_evt;
        std::size_t moved_seq = 0, state_seq = 0;
        FIVE_CHECK(client.wait_event_after("move_made", mark, &moved, &moved_seq));
        FIVE_CHECK(client.wait_event_after("state", mark, &state_evt, &state_seq));
        FIVE_CHECK(moved_seq < state_seq);
        {
            const Json move = test::field(event_payload(moved), "move");
            FIVE_CHECK(test::str(move, "color") == "black");
            FIVE_CHECK(test::str(move, "source") == "human");
            FIVE_CHECK(test::u64(move, "x") == 7 && test::u64(move, "y") == 7);
            FIVE_CHECK(!test::has(move, "request_id"));
            FIVE_CHECK(test::u64(event_payload(moved), "state_version") == 2);
        }
        const Json state = event_payload(state_evt);
        FIVE_CHECK(test::u64(state, "state_version") == 2);
        FIVE_CHECK(test::str(state, "phase") == "human_turn");
        FIVE_CHECK(test::str(state, "side_to_move") == "white");
        FIVE_CHECK(test::field(state, "move_history").as_array().size() == 1);
        FIVE_CHECK(test::u64(state, "move_count") == 1);
        FIVE_CHECK(!test::has(test::field(state, "move_history").as_array()[0], "request_id"));
        FIVE_CHECK(test::field(state, "cells").as_array()[7 * 15 + 7].as_string() == "black");
        FIVE_CHECK(test::field(state, "legal_moves").as_array().size() == 224);
        FIVE_CHECK(test::u64(test::field(state, "last_move"), "x") == 7);
        FIVE_CHECK(test::u64(test::field(state, "last_move"), "y") == 7);
    }
    // version_conflict
    {
        Json resp = make_move(client, 6, ng.session, 8, 8, 1);
        FIVE_CHECK(!test::resp_ok(resp) && test::error_code(resp) == "version_conflict");
        FIVE_CHECK(test::u64(test::field(test::resp_error(resp), "details"), "current_state_version") == 2);
        FIVE_CHECK(test::u64(test::resp_error(resp), "state_version") == 2);
    }
    // Missing expected_version
    {
        Json resp = client.request(7, "make_move", test::obj({{"x", Json(8)}, {"y", Json(8)}}), ng.session);
        FIVE_CHECK(!test::resp_ok(resp) && test::error_code(resp) == "invalid_request");
    }
    // Illegal moves
    {
        Json resp = make_move(client, 8, ng.session, 7, 7, 2);
        FIVE_CHECK(!test::resp_ok(resp) && test::error_code(resp) == "illegal_move");
        resp = make_move(client, 9, ng.session, 15, 0, 2);
        FIVE_CHECK(!test::resp_ok(resp) && test::error_code(resp) == "illegal_move");
        resp = client.request(10, "make_move", test::obj({{"x", Json(-1)}, {"y", Json(0)}, {"expected_version", Json(2)}}),
                              ng.session);
        FIVE_CHECK(!test::resp_ok(resp) && test::error_code(resp) == "illegal_move");
        resp = client.request(11, "make_move", test::obj({{"expected_version", Json(2)}}), ng.session);
        FIVE_CHECK(!test::resp_ok(resp) && test::error_code(resp) == "illegal_move");
        resp = client.request(12, "make_move", test::obj({{"x", Json(8)}, {"y", Json(8)}, {"expected_version", Json(2)},
                                                          {"unknown_field", Json("x")}}),
                              ng.session);
        FIVE_CHECK(test::resp_ok(resp));
        FIVE_CHECK(test::u64(test::resp_data(resp), "state_version") == 3);
        FIVE_CHECK(test::field(test::resp_data(resp), "state_version").is_integer());
    }
    // get_state / get_legal_moves
    {
        Json resp = get_state(client, 14, ng.session);
        FIVE_CHECK(test::resp_ok(resp));
        const Json state = state_of(resp);
        FIVE_CHECK(test::u64(state, "state_version") == 3);
        FIVE_CHECK(test::field(state, "move_history").as_array().size() == 2);
        FIVE_CHECK(test::str(state, "side_to_move") == "black");
        resp = client.request(15, "get_legal_moves", Json(Json::Object{}), ng.session);
        FIVE_CHECK(test::resp_ok(resp));
        FIVE_CHECK(test::field(test::resp_data(resp), "moves").as_array().size() == 223);
    }
    // get_record
    {
        Json resp = client.request(16, "get_record", Json(Json::Object{}), ng.session);
        FIVE_CHECK(test::resp_ok(resp));
        const Json record = test::field(test::resp_data(resp), "record");
        FIVE_CHECK(test::str(record, "schema_version") == "1.0");
        FIVE_CHECK(test::str(record, "protocol_version") == "1.0");
        FIVE_CHECK(test::str(record, "session") == ng.session);
        FIVE_CHECK(test::str(record, "rule_id") == "freestyle-gomoku");
        FIVE_CHECK(test::u64(record, "rule_version") == 1);
        FIVE_CHECK(test::find(record, "rule_config") != nullptr);
        FIVE_CHECK(test::find(record, "config_hash") != nullptr);
        const std::string config_hash = test::str(record, "config_hash");
        FIVE_CHECK(config_hash.rfind("sha256-cjson-v1:", 0) == 0);
        FIVE_CHECK(test::field(record, "moves").as_array().size() == 2);
        FIVE_CHECK(test::u64(record, "final_state_version") == 3);
        FIVE_CHECK(test::field(record, "result").is_null());
        FIVE_CHECK(test::str(record, "final_hash").size() == 16);
        FIVE_CHECK(test::str(record, "first_player") == "black");
        FIVE_CHECK(test::str(test::field(record, "moves").as_array()[0], "color") == "black");
        FIVE_CHECK(test::str(test::field(record, "moves").as_array()[1], "color") == "white");
        FIVE_CHECK(!test::has(record, "search_stats"));
    }
    // undo default 1, errors, and undo-to-empty.
    {
        const std::size_t mark = client.mark();
        Json resp = client.request(17, "undo", test::obj({{"expected_version", Json(3)}}), ng.session);
        FIVE_CHECK(test::resp_ok(resp));
        FIVE_CHECK(test::u64(test::resp_data(resp), "applied_plies") == 1);
        FIVE_CHECK(test::u64(test::resp_data(resp), "state_version") == 4);
        {
            const Json undo_state = test::field(test::resp_data(resp), "state");
            FIVE_CHECK(test::u64(undo_state, "state_version") == 4);
            FIVE_CHECK(test::u64(undo_state, "move_count") == 1);
        }
        Json state_evt;
        FIVE_CHECK(client.wait_event_after("state", mark, &state_evt));
        const Json state = event_payload(state_evt);
        FIVE_CHECK(test::u64(state, "state_version") == 4);
        FIVE_CHECK(test::field(state, "move_history").as_array().size() == 1);
        FIVE_CHECK(test::str(state, "side_to_move") == "white");
    }
    {
        Json resp = client.request(18, "undo", test::obj({{"expected_version", Json(4)}, {"plies", Json(2)}}), ng.session);
        FIVE_CHECK(!test::resp_ok(resp) && test::error_code(resp) == "invalid_request");
        resp = client.request(19, "undo", test::obj({{"expected_version", Json(4)}, {"plies", Json(0)}}), ng.session);
        FIVE_CHECK(!test::resp_ok(resp) && test::error_code(resp) == "invalid_request");
        resp = client.request(20, "undo", test::obj({{"expected_version", Json(3)}}), ng.session);
        FIVE_CHECK(!test::resp_ok(resp) && test::error_code(resp) == "version_conflict");
        resp = client.request(21, "undo", test::obj({{"expected_version", Json(4)}}), ng.session);
        FIVE_CHECK(test::resp_ok(resp));
        FIVE_CHECK(test::u64(test::resp_data(resp), "applied_plies") == 1);
        FIVE_CHECK(test::u64(test::resp_data(resp), "state_version") == 5);
    }
    {
        Json resp = get_state(client, 22, ng.session);
        FIVE_CHECK(test::resp_ok(resp));
        const Json state = state_of(resp);
        FIVE_CHECK(test::field(state, "move_history").as_array().empty());
        FIVE_CHECK(test::str(state, "side_to_move") == "black");
        {
            Json rec = client.request(23, "get_record", Json(Json::Object{}), ng.session);
            FIVE_CHECK(test::u64(test::field(test::resp_data(rec), "record"), "final_state_version") == 5);
        }
    }
    // Win, game_over, post-game errors, terminal undo allowed.
    std::uint64_t version = 5;
    std::uint64_t id = 30;
    const std::vector<std::pair<unsigned, unsigned>> win_moves = {{0, 0}, {0, 1}, {1, 0}, {1, 1}, {2, 0},
                                                                 {2, 1}, {3, 0}, {3, 1}, {4, 0}};
    std::size_t last_mark = client.mark();
    for (std::size_t i = 0; i < win_moves.size(); ++i) {
        last_mark = client.mark();
        Json resp = make_move(client, id++, ng.session, win_moves[i].first, win_moves[i].second, version);
        FIVE_CHECK(test::resp_ok(resp));
        if (!test::resp_ok(resp)) return;
        version = test::u64(test::resp_data(resp), "state_version");
    }
    FIVE_CHECK(version == 14);
    {
        Json over;
        std::size_t over_seq = 0;
        FIVE_CHECK(client.wait_event_after("game_over", last_mark, &over, &over_seq));
        const Json payload = event_payload(over);
        FIVE_CHECK(test::u64(payload, "state_version") == 14);
        const Json result = test::field(payload, "result");
        FIVE_CHECK(test::str(result, "winner") == "black");
        FIVE_CHECK(test::str(result, "reason") == "five");
        FIVE_CHECK(test::u64(result, "state_version") == 14);
        FIVE_CHECK(test::field(result, "winning_cells").as_array().size() == 5);
    }
    {
        Json resp = get_state(client, id++, ng.session);
        FIVE_CHECK(test::resp_ok(resp));
        const Json state = state_of(resp);
        FIVE_CHECK(test::str(state, "phase") == "game_over");
        FIVE_CHECK(test::str(test::field(state, "result"), "winner") == "black");
        FIVE_CHECK(test::field(state, "legal_moves").as_array().empty());
        resp = make_move(client, id++, ng.session, 5, 5, version);
        FIVE_CHECK(!test::resp_ok(resp) && test::error_code(resp) == "game_over");
        resp = client.request(id++, "request_ai", Json(Json::Object{}), ng.session);
        FIVE_CHECK(!test::resp_ok(resp) && test::error_code(resp) == "game_over");
    }
    {
        const std::size_t mark = client.mark();
        Json resp = client.request(id++, "undo", test::obj({{"expected_version", Json(version)}}), ng.session);
        FIVE_CHECK(test::resp_ok(resp));
        FIVE_CHECK(test::u64(test::resp_data(resp), "state_version") == 15);
        Json state_evt;
        FIVE_CHECK(client.wait_event_after("state", mark, &state_evt));
        const Json state = event_payload(state_evt);
        FIVE_CHECK(test::str(state, "phase") == "human_turn");
        FIVE_CHECK(test::field(state, "result").is_null());
        FIVE_CHECK(test::field(state, "move_history").as_array().size() == 8);
        {
            Json rec = client.request(id++, "get_record", Json(Json::Object{}), ng.session);
            FIVE_CHECK(test::field(test::field(test::resp_data(rec), "record"), "result").is_null());
        }
    }
}

void test_ai_hint_cancel_supersede() {
    service::GameService service;
    test::Client client(service);
    FIVE_CHECK(test::resp_ok(client.hello()));
    Json session_search = search_obj({{"max_simulations", Json(15)},
                                      {"time_limit_ms", Json(5000)},
                                      {"threads", Json(1)},
                                      {"seed", Json("7")}});
    NewGame ng = new_game(client, 2, true, session_search);
    FIVE_CHECK(test::resp_ok(ng.resp));
    const std::string sid = ng.session;
    FIVE_CHECK(test::resp_ok(make_move(client, 3, sid, 7, 7, 1)));

    // --- AI move: thinking -> search_finished -> move_made -> state ---
    std::uint64_t request_ai_id = 0;
    std::string best_move_json;
    {
        const std::size_t mark = client.mark();
        Json resp = client.request(4, "request_ai", test::obj({{"expected_version", Json(2)}}), sid);
        FIVE_CHECK(test::resp_ok(resp));
        request_ai_id = test::u64(test::resp_data(resp), "request_id");
        FIVE_CHECK(request_ai_id >= 1);
        std::size_t resp_seq = 0;
        client.wait_resp(4, &resp_seq);
        Json state_evt;
        std::size_t state_seq = 0;
        FIVE_CHECK(client.wait_event_after("state", mark, &state_evt, &state_seq));
        FIVE_CHECK(state_seq > resp_seq);
        const Json state = event_payload(state_evt);
        FIVE_CHECK(test::u64(state, "state_version") == 3);
        FIVE_CHECK(test::str(state, "phase") == "ai_thinking");
        FIVE_CHECK(test::u64(state, "active_request_id") == request_ai_id);

        Json thinking;
        std::size_t thinking_seq = 0;
        FIVE_CHECK(client.wait_event_after("thinking", mark, &thinking, &thinking_seq));
        {
            const Json p = event_payload(thinking);
            FIVE_CHECK(test::u64(p, "request_id") == request_ai_id);
            FIVE_CHECK(test::str(p, "purpose") == "ai_move");
            FIVE_CHECK(test::u64(p, "state_version") == 3);
            const Json stats = test::field(p, "stats");
            FIVE_CHECK(test::str(stats, "engine_id") == "classic-mcts");
            FIVE_CHECK(test::str(stats, "seed_used") == "7");
            FIVE_CHECK(test::boolean(stats, "fallback_used") == false);
            FIVE_CHECK(test::field(stats, "fallback_reason").is_null());
            FIVE_CHECK(test::u64(stats, "threads_effective") == 1);
            FIVE_CHECK(test::field(p, "candidates").is_array());
        }
        Json finished;
        std::size_t finished_seq = 0;
        FIVE_CHECK(client.wait_event_after("search_finished", mark, &finished, &finished_seq));
        FIVE_CHECK(finished_seq > thinking_seq);
        const Json fp = event_payload(finished);
        FIVE_CHECK(test::u64(fp, "request_id") == request_ai_id);
        FIVE_CHECK(test::str(fp, "purpose") == "ai_move");
        FIVE_CHECK(test::u64(fp, "state_version") == 3);
        FIVE_CHECK(test::str(fp, "outcome") == "completed");
        FIVE_CHECK(test::str(fp, "stop_reason") == "max_simulations");
        FIVE_CHECK(!test::field(fp, "best").is_null());
        const Json stats = test::field(fp, "stats");
        FIVE_CHECK(test::u64(stats, "simulations") == 15);
        FIVE_CHECK(test::str(stats, "seed_used") == "7");
        FIVE_CHECK(test::str(stats, "engine_id") == "classic-mcts");
        FIVE_CHECK(test::field(stats, "model_id").is_null());
        FIVE_CHECK(test::u64(stats, "threads_effective") == 1);
        FIVE_CHECK(test::find(fp, "effective_search") != nullptr);
        {
            const Json effective = test::field(fp, "effective_search");
            FIVE_CHECK(test::str(effective, "engine_id") == "classic-mcts");
            FIVE_CHECK(test::u64(effective, "max_simulations") == 15);
            FIVE_CHECK(test::u64(effective, "threads") == 1);
            const Json limits = test::field(fp, "limits_applied");
            FIVE_CHECK(test::u64(limits, "time_limit_ms_max") == 60000);
            FIVE_CHECK(test::u64(limits, "max_simulations_max") == 5000000);
            FIVE_CHECK(test::u64(limits, "max_depth_max") == 64);
            FIVE_CHECK(test::u64(limits, "threads_max") >= 1);
            FIVE_CHECK(test::u64(limits, "max_candidates_max") == 225);
        }
        FIVE_CHECK(test::str(fp, "config_hash").rfind("sha256-cjson-v1:", 0) == 0);
        const Json candidates = test::field(fp, "candidates");
        FIVE_CHECK(!candidates.as_array().empty());
        std::uint64_t prev_visits = ~0ull;
        for (const Json& candidate : candidates.as_array()) {
            FIVE_CHECK(test::u64(candidate, "visits") > 0);
            if (prev_visits != ~0ull) FIVE_CHECK(prev_visits >= test::u64(candidate, "visits"));
            prev_visits = test::u64(candidate, "visits");
            FIVE_CHECK(test::field(candidate, "q").is_double() || test::field(candidate, "q").is_integer());
        }
        const Json best = test::field(fp, "best");
        FIVE_CHECK(test::u64(best, "x") < 15 && test::u64(best, "y") < 15);
        best_move_json = best.dump();
        Json moved;
        std::size_t moved_seq = 0;
        FIVE_CHECK(client.wait_event_after("move_made", mark, &moved, &moved_seq));
        FIVE_CHECK(moved_seq > finished_seq);
        {
            const Json mp = event_payload(moved);
            FIVE_CHECK(test::u64(mp, "state_version") == 4);
            const Json move = test::field(mp, "move");
            FIVE_CHECK(test::str(move, "color") == "white");
            FIVE_CHECK(test::str(move, "source") == "ai");
            FIVE_CHECK(test::u64(move, "request_id") == request_ai_id);
            FIVE_CHECK(move.dump() == best_move_json || (test::u64(move, "x") == test::u64(best, "x") &&
                                                         test::u64(move, "y") == test::u64(best, "y")));
            FIVE_CHECK(test::find(mp, "stats") != nullptr);
            FIVE_CHECK(test::u64(test::field(mp, "stats"), "simulations") == 15);
        }
        Json state_after;
        FIVE_CHECK(client.wait_event_after("state", moved_seq, &state_after));
        {
            const Json state = event_payload(state_after);
            FIVE_CHECK(test::u64(state, "state_version") == 4);
            FIVE_CHECK(test::str(state, "phase") == "human_turn");
            FIVE_CHECK(test::str(state, "side_to_move") == "black");
            FIVE_CHECK(test::field(state, "active_request_id").is_null());
            FIVE_CHECK(test::field(state, "move_history").as_array().size() == 2);
            FIVE_CHECK(test::u64(state, "move_count") == 2);
            FIVE_CHECK(test::str(test::field(state, "move_history").as_array()[1], "source") == "ai");
            FIVE_CHECK(test::u64(test::field(state, "move_history").as_array()[1], "request_id") == request_ai_id);
        }
    }
    // request_ai on human turn
    {
        Json resp = client.request(5, "request_ai", Json(Json::Object{}), sid);
        FIVE_CHECK(!test::resp_ok(resp) && test::error_code(resp) == "not_your_turn");
    }
    // --- hint: no state event, no move, state_version unchanged ---
    std::uint64_t hint_id = 0;
    {
        const std::size_t mark = client.mark();
        Json resp = client.request(6, "request_hint",
                                   test::obj({{"search", Json(test::obj({{"max_simulations", Json(20)},
                                                                           {"threads", Json(1)},
                                                                           {"seed", Json("3")}}))}}),
                                   sid);
        FIVE_CHECK(test::resp_ok(resp));
        hint_id = test::u64(test::resp_data(resp), "request_id");
        Json finished;
        std::size_t finished_seq = 0;
        FIVE_CHECK(client.wait_event_after("search_finished", mark, &finished, &finished_seq));
        const Json fp = event_payload(finished);
        FIVE_CHECK(test::u64(fp, "request_id") == hint_id);
        FIVE_CHECK(test::str(fp, "purpose") == "hint");
        FIVE_CHECK(test::str(fp, "outcome") == "completed");
        FIVE_CHECK(test::u64(fp, "state_version") == 4);
        FIVE_CHECK(test::u64(test::field(fp, "stats"), "simulations") == 20);
        FIVE_CHECK(test::str(test::field(fp, "stats"), "seed_used") == "3");
        FIVE_CHECK(!test::field(fp, "best").is_null());
        // No state / move_made events caused by hint (only thinking allowed).
        const auto lines = client.inbox.snapshot();
        for (std::size_t i = mark; i < lines.size(); ++i) {
            if (lines[i].is_object() && test::has(lines[i], "kind") && test::str(lines[i], "kind") == "evt") {
                const std::string name = test::str(lines[i], "name");
                FIVE_CHECK(name != "state" && name != "move_made" && name != "game_over");
            }
        }
        Json state = state_of(get_state(client, 7, sid));
        FIVE_CHECK(test::u64(state, "state_version") == 4);
        FIVE_CHECK(test::field(state, "move_history").as_array().size() == 2);
    }
    // get_record now includes AI search stats for ply 2.
    {
        Json resp = client.request(8, "get_record", Json(Json::Object{}), sid);
        FIVE_CHECK(test::resp_ok(resp));
        const Json record = test::field(test::resp_data(resp), "record");
        const Json search_stats = test::field(record, "search_stats");
        FIVE_CHECK(search_stats.as_array().size() == 1);
        FIVE_CHECK(test::u64(search_stats.as_array()[0], "ply") == 2);
        FIVE_CHECK(test::u64(search_stats.as_array()[0], "request_id") == request_ai_id);
        FIVE_CHECK(test::field(test::field(search_stats.as_array()[0], "stats"), "engine_id").as_string() ==
                   "classic-mcts");
        FIVE_CHECK(test::str(record, "engine_id") == "classic-mcts");
    }
    // --- make second black move, start slow AI search, test search_in_progress/cancel ---
    FIVE_CHECK(test::resp_ok(make_move(client, 9, sid, 8, 8, 4)));
    std::uint64_t slow_id = 0;
    {
        const std::size_t mark = client.mark();
        Json resp = client.request(
            10, "request_ai",
            test::obj({{"expected_version", Json(5)},
                       {"search", Json(test::obj({{"time_limit_ms", Json(4000)},
                                                  {"max_simulations", Json(5000000)},
                                                  {"max_depth", Json(64)},
                                                  {"threads", Json(1)},
                                                  {"seed", Json("55")}}))}}),
            sid);
        FIVE_CHECK(test::resp_ok(resp));
        slow_id = test::u64(test::resp_data(resp), "request_id");
        Json state_evt;
        FIVE_CHECK(client.wait_event_after("state", mark, &state_evt));
        FIVE_CHECK(test::str(event_payload(state_evt), "phase") == "ai_thinking");
        FIVE_CHECK(test::u64(event_payload(state_evt), "active_request_id") == slow_id);
    }
    {
        Json resp = client.request(11, "request_ai", Json(Json::Object{}), sid);
        FIVE_CHECK(!test::resp_ok(resp) && test::error_code(resp) == "search_in_progress");
        FIVE_CHECK(test::u64(test::field(test::resp_error(resp), "details"), "active_request_id") == slow_id);
        resp = client.request(12, "request_hint", Json(Json::Object{}), sid);
        FIVE_CHECK(!test::resp_ok(resp) && test::error_code(resp) == "search_in_progress");
        resp = make_move(client, 13, sid, 9, 9, 6);
        FIVE_CHECK(!test::resp_ok(resp) && test::error_code(resp) == "not_your_turn");
        resp = client.request(14, "cancel", test::obj({{"request_id", Json(999999)}}), sid);
        FIVE_CHECK(test::resp_ok(resp));
        FIVE_CHECK(!test::boolean(test::resp_data(resp), "cancelled"));
        Json state = state_of(get_state(client, 15, sid));
        FIVE_CHECK(test::str(state, "phase") == "ai_thinking");
        FIVE_CHECK(test::u64(state, "active_request_id") == slow_id);
    }
    {
        const std::size_t mark = client.mark();
        Json resp = client.request(16, "cancel", test::obj({{"request_id", Json(slow_id)}}), sid);
        FIVE_CHECK(test::resp_ok(resp));
        FIVE_CHECK(test::boolean(test::resp_data(resp), "cancelled"));
        Json finished;
        std::size_t finished_seq = 0;
        FIVE_CHECK(client.wait_event_after("search_finished", mark, &finished, &finished_seq));
        const Json fp = event_payload(finished);
        FIVE_CHECK(test::u64(fp, "request_id") == slow_id);
        FIVE_CHECK(test::str(fp, "purpose") == "ai_move");
        FIVE_CHECK(test::str(fp, "outcome") == "cancelled");
        FIVE_CHECK(test::str(fp, "stop_reason") == "cancelled");
        FIVE_CHECK(test::str(fp, "cancel_cause") == "user");
        Json state_evt;
        std::size_t state_seq = 0;
        FIVE_CHECK(client.wait_event_after("state", mark, &state_evt, &state_seq));
        FIVE_CHECK(state_seq > finished_seq);
        const Json state = event_payload(state_evt);
        FIVE_CHECK(test::u64(state, "state_version") == 7);
        FIVE_CHECK(test::str(state, "phase") == "ai_turn");
        FIVE_CHECK(test::field(state, "active_request_id").is_null());
        FIVE_CHECK(test::field(state, "move_history").as_array().size() == 3);
        // The cancelled request must not have moved.
        Json state_resp = get_state(client, 17, sid);
        FIVE_CHECK(test::u64(state_of(state_resp), "state_version") == 7);
        FIVE_CHECK(test::field(state_of(state_resp), "move_history").as_array().size() == 3);
        resp = client.request(18, "cancel", test::obj({{"all", Json(true)}}), sid);
        FIVE_CHECK(test::resp_ok(resp) && !test::boolean(test::resp_data(resp), "cancelled"));
    }
    // AI can retry after user cancel; use a fast search override.
    {
        const std::size_t mark = client.mark();
        Json resp = client.request(
            19, "request_ai",
            test::obj({{"expected_version", Json(7)},
                       {"search", Json(test::obj({{"max_simulations", Json(8)},
                                                  {"threads", Json(1)},
                                                  {"seed", Json("11")}}))}}),
            sid);
        FIVE_CHECK(test::resp_ok(resp));
        Json moved;
        FIVE_CHECK(client.wait_event_after("move_made", mark, &moved));
        FIVE_CHECK(test::u64(event_payload(moved), "state_version") == 9);
    }
    // Cancel hint: state_version does not change and no state event is emitted.
    std::uint64_t slow_hint = 0;
    {
        const std::size_t mark = client.mark();
        Json resp = client.request(
            20, "request_hint",
            test::obj({{"search", Json(test::obj({{"time_limit_ms", Json(4000)},
                                                  {"max_simulations", Json(5000000)},
                                                  {"max_depth", Json(64)},
                                                  {"threads", Json(1)},
                                                  {"seed", Json("66")}}))}}),
            sid);
        FIVE_CHECK(test::resp_ok(resp));
        slow_hint = test::u64(test::resp_data(resp), "request_id");
        const std::size_t cancel_mark = client.mark();
        resp = client.request(21, "cancel", test::obj({{"request_id", Json(slow_hint)}}), sid);
        FIVE_CHECK(test::resp_ok(resp) && test::boolean(test::resp_data(resp), "cancelled"));
        Json finished;
        FIVE_CHECK(client.wait_event_after("search_finished", cancel_mark, &finished));
        const Json fp = event_payload(finished);
        FIVE_CHECK(test::u64(fp, "request_id") == slow_hint);
        FIVE_CHECK(test::str(fp, "purpose") == "hint");
        FIVE_CHECK(test::str(fp, "outcome") == "cancelled");
        FIVE_CHECK(test::str(fp, "cancel_cause") == "user");
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        for (std::size_t i = cancel_mark; i < client.mark(); ++i) {
            const Json line = client.inbox.at(i);
            if (test::str(line, "kind") == "evt") FIVE_CHECK(test::str(line, "name") != "state");
        }
        FIVE_CHECK(test::u64(state_of(get_state(client, 22, sid)), "state_version") == 9);
        (void)mark;
    }
    // --- restart (new_game) during thinking supersedes old search & isolates sessions ---
    {
        NewGame slow = new_game(client, 30, true,
                                test::obj({{"time_limit_ms", Json(4000)},
                                           {"max_simulations", Json(5000000)},
                                           {"max_depth", Json(64)},
                                           {"threads", Json(1)},
                                           {"seed", Json("77")}}));
        FIVE_CHECK(test::resp_ok(slow.resp));
        FIVE_CHECK(test::resp_ok(make_move(client, 31, slow.session, 7, 7, 1)));
        const std::size_t thinking_mark = client.mark();
        Json resp = client.request(32, "request_ai", test::obj({{"expected_version", Json(2)}}), slow.session);
        FIVE_CHECK(test::resp_ok(resp));
        const std::uint64_t old_request = test::u64(test::resp_data(resp), "request_id");
        Json state_evt;
        FIVE_CHECK(client.wait_event_after("state", thinking_mark, &state_evt));
        FIVE_CHECK(test::str(event_payload(state_evt), "phase") == "ai_thinking");
        const std::size_t mark = client.mark();
        NewGame fresh = new_game(client, 33, false);
        FIVE_CHECK(test::resp_ok(fresh.resp));
        std::size_t resp_seq = 0;
        client.wait_resp(33, &resp_seq);
        // search_finished for the old session must precede the new_game response.
        bool found_cancel_before = false;
        std::size_t cancel_seq = 0;
        {
            Json cancel_evt;
            for (std::size_t i = mark; i < resp_seq; ++i) {
                const Json line = client.inbox.at(i);
                if (test::str(line, "kind") == "evt" && test::str(line, "name") == "search_finished") {
                    const Json p = event_payload(line);
                    if (test::u64(p, "request_id") == old_request &&
                        test::str(p, "outcome") == "cancelled" &&
                        test::str(p, "cancel_cause") == "superseded") {
                        found_cancel_before = true;
                        cancel_seq = i;
                        cancel_evt = line;
                    }
                }
            }
            FIVE_CHECK(found_cancel_before);
            if (found_cancel_before) FIVE_CHECK(test::str(cancel_evt, "session") == slow.session);
        }
        // events_after: state of the new session after the response.
        {
            Json after_state;
            bool found = false;
            for (std::size_t i = resp_seq + 1; i < client.mark(); ++i) {
                const Json line = client.inbox.at(i);
                if (test::str(line, "kind") == "evt" && test::str(line, "name") == "state") {
                    if (test::str(event_payload(line), "session") == fresh.session &&
                        test::u64(event_payload(line), "state_version") == 1) {
                        found = true;
                    }
                }
            }
            FIVE_CHECK(found);
            (void)after_state;
        }
        // Old session inaccessible, and no late move/state events from the superseded session.
        FIVE_CHECK(test::error_code(get_state(client, 34, slow.session)) == "session_not_found");
        std::this_thread::sleep_for(std::chrono::milliseconds(120));
        for (std::size_t i = resp_seq + 1; i < client.mark(); ++i) {
            const Json line = client.inbox.at(i);
            if (test::str(line, "kind") == "evt") {
                FIVE_CHECK(test::str(line, "session") != slow.session);
            }
        }
        (void)cancel_seq;
    }
    // --- undo during thinking supersedes search and removes the last move ---
    {
        NewGame slow = new_game(client, 40, true,
                                test::obj({{"time_limit_ms", Json(4000)},
                                           {"max_simulations", Json(5000000)},
                                           {"max_depth", Json(64)},
                                           {"threads", Json(1)},
                                           {"seed", Json("88")}}));
        FIVE_CHECK(test::resp_ok(slow.resp));
        FIVE_CHECK(test::resp_ok(make_move(client, 41, slow.session, 7, 7, 1)));
        const std::size_t mark_ai = client.mark();
        Json resp = client.request(42, "request_ai", test::obj({{"expected_version", Json(2)}}), slow.session);
        FIVE_CHECK(test::resp_ok(resp));
        const std::uint64_t ai_request = test::u64(test::resp_data(resp), "request_id");
        Json ai_state;
        FIVE_CHECK(client.wait_event_after("state", mark_ai, &ai_state));
        FIVE_CHECK(test::u64(event_payload(ai_state), "state_version") == 3);
        const std::size_t mark = client.mark();
        resp = client.request(43, "undo", test::obj({{"expected_version", Json(3)}, {"plies", Json(1)}}),
                              slow.session);
        FIVE_CHECK(test::resp_ok(resp));
        FIVE_CHECK(test::u64(test::resp_data(resp), "applied_plies") == 1);
        FIVE_CHECK(test::u64(test::resp_data(resp), "state_version") == 4);
        std::size_t resp_seq = 0;
        client.wait_resp(43, &resp_seq);
        // search_finished must be before resp (events_before).
        bool found_cancel_before = false;
        for (std::size_t i = mark; i < resp_seq; ++i) {
            const Json line = client.inbox.at(i);
            if (test::str(line, "kind") == "evt" && test::str(line, "name") == "search_finished") {
                const Json p = event_payload(line);
                if (test::u64(p, "request_id") == ai_request &&
                    test::str(p, "outcome") == "cancelled" &&
                    test::str(p, "cancel_cause") == "superseded") {
                    found_cancel_before = true;
                }
            }
        }
        FIVE_CHECK(found_cancel_before);
        Json state_evt;
        std::size_t state_seq = 0;
        FIVE_CHECK(client.wait_event_after("state", mark, &state_evt, &state_seq));
        FIVE_CHECK(state_seq > resp_seq);
        {
            const Json state = event_payload(state_evt);
            FIVE_CHECK(test::u64(state, "state_version") == 4);
            FIVE_CHECK(test::field(state, "move_history").as_array().empty());
            FIVE_CHECK(test::str(state, "phase") == "human_turn");
            FIVE_CHECK(test::str(state, "side_to_move") == "black");
            FIVE_CHECK(test::field(state, "result").is_null());
            FIVE_CHECK(test::field(state, "active_request_id").is_null());
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        for (std::size_t i = resp_seq + 1; i < client.mark(); ++i) {
            const Json line = client.inbox.at(i);
            if (test::str(line, "kind") == "evt" && test::str(line, "name") == "move_made") {
                FIVE_CHECK(false);
            }
        }
    }
}

void test_set_options_and_validation() {
    service::GameService service;
    test::Client client(service);
    FIVE_CHECK(test::resp_ok(client.hello()));
    NewGame ng = new_game(client, 2, false);
    FIVE_CHECK(test::resp_ok(ng.resp));
    const std::string sid = ng.session;
    {
        const std::size_t mark = client.mark();
        Json resp = client.request(
            3, "set_options",
            test::obj({{"search", Json(test::obj({{"max_simulations", Json(25)},
                                                  {"threads", Json(1)},
                                                  {"seed", Json("11")}}))}}),
            sid);
        FIVE_CHECK(test::resp_ok(resp));
        const Json search = test::field(test::resp_data(resp), "search");
        FIVE_CHECK(test::str(search, "engine_id") == "classic-mcts");
        FIVE_CHECK(test::u64(search, "max_simulations") == 25);
        FIVE_CHECK(test::str(search, "seed") == "11");
        FIVE_CHECK(test::u64(search, "threads") == 1);
        std::this_thread::sleep_for(std::chrono::milliseconds(30));
        for (std::size_t i = mark; i < client.mark(); ++i) {
            const Json line = client.inbox.at(i);
            if (test::str(line, "kind") == "evt") FIVE_CHECK(test::str(line, "name") != "state");
        }
        FIVE_CHECK(test::u64(state_of(get_state(client, 4, sid)), "state_version") == 1);
    }
    {
        Json resp = client.request(5, "set_options", test::obj({{"rule_config", Json(test::obj({{"win_length", Json(5)}}))}}),
                                   sid);
        FIVE_CHECK(!test::resp_ok(resp) && test::error_code(resp) == "requires_new_game");
        resp = client.request(6, "set_options", test::obj({{"rule_id", Json("freestyle-gomoku")}}), sid);
        FIVE_CHECK(!test::resp_ok(resp) && test::error_code(resp) == "requires_new_game");
        resp = client.request(
            7, "set_options",
            test::obj({{"players", Json(test::obj({{"white", Json(test::obj({{"type", Json("ai")},
                                                                           {"difficulty", Json("nope")}}))}}))}}),
            sid);
        FIVE_CHECK(!test::resp_ok(resp) && test::error_code(resp) == "invalid_config");
        FIVE_CHECK(test::str(test::field(test::resp_error(resp), "details"), "field") == "difficulty");
        resp = client.request(
            8, "set_options",
            test::obj({{"search", Json(test::obj({{"time_limit_ms", Json(999999)}}))}}), sid);
        FIVE_CHECK(!test::resp_ok(resp) && test::error_code(resp) == "out_of_range");
        FIVE_CHECK(test::str(test::field(test::resp_error(resp), "details"), "field") == "time_limit_ms");
        resp = client.request(
            9, "set_options",
            test::obj({{"expected_version", Json(1)},
                       {"players", Json(test::obj({{"white", Json(test::obj({{"type", Json("ai")},
                                                                              {"difficulty", Json("easy")}}))}}))}}),
            sid);
        FIVE_CHECK(test::resp_ok(resp));
        const Json players = test::field(test::resp_data(resp), "players");
        FIVE_CHECK(test::str(test::field(players, "white"), "type") == "ai");
        FIVE_CHECK(test::str(test::field(players, "white"), "difficulty") == "easy");
        Json state_evt;
        std::size_t state_seq = 0;
        FIVE_CHECK(client.wait_event_after("state", client.mark() - 1, &state_evt, &state_seq));
        const Json state = event_payload(state_evt);
        FIVE_CHECK(test::u64(state, "state_version") == 2);
        FIVE_CHECK(test::str(test::field(test::field(state, "players"), "white"), "type") == "ai");
    }
    // Players change supersedes an active search.
    {
        FIVE_CHECK(test::resp_ok(make_move(client, 10, sid, 7, 7, 2)));
        const std::size_t mark = client.mark();
        Json resp = client.request(
            11, "request_ai",
            test::obj({{"expected_version", Json(3)},
                       {"search", Json(test::obj({{"time_limit_ms", Json(4000)},
                                                  {"max_simulations", Json(5000000)},
                                                  {"max_depth", Json(64)},
                                                  {"threads", Json(1)},
                                                  {"seed", Json("9")}}))}}),
            sid);
        FIVE_CHECK(test::resp_ok(resp));
        const std::uint64_t active_id = test::u64(test::resp_data(resp), "request_id");
        Json thinking_state;
        FIVE_CHECK(client.wait_event_after("state", mark, &thinking_state));
        FIVE_CHECK(test::str(event_payload(thinking_state), "phase") == "ai_thinking");
        const std::size_t opt_mark = client.mark();
        resp = client.request(
            12, "set_options",
            test::obj({{"players", Json(test::obj({{"white", Json(test::obj({{"type", Json("human")}}))}}))}}), sid);
        FIVE_CHECK(test::resp_ok(resp));
        std::size_t resp_seq = 0;
        client.wait_resp(12, &resp_seq);
        bool cancel_before = false;
        for (std::size_t i = opt_mark; i < resp_seq; ++i) {
            const Json line = client.inbox.at(i);
            if (test::str(line, "kind") == "evt" && test::str(line, "name") == "search_finished") {
                const Json p = event_payload(line);
                if (test::u64(p, "request_id") == active_id && test::str(p, "outcome") == "cancelled" &&
                    test::str(p, "cancel_cause") == "superseded") {
                    cancel_before = true;
                }
            }
        }
        FIVE_CHECK(cancel_before);
        Json state_evt;
        std::size_t state_seq = 0;
        FIVE_CHECK(client.wait_event_after("state", opt_mark, &state_evt, &state_seq));
        FIVE_CHECK(state_seq > resp_seq);
        const Json state = event_payload(state_evt);
        FIVE_CHECK(test::str(test::field(test::field(state, "players"), "white"), "type") == "human");
        FIVE_CHECK(test::str(state, "phase") == "human_turn");
        FIVE_CHECK(test::field(state, "active_request_id").is_null());
    }
    // new_game validation errors
    {
        JsonObject payload;
        payload["game"] = Json(test::obj({{"rule_id", Json("nope")}, {"rule_version", Json(1)},
                                         {"rule_config", Json(Json::Object{})}, {"players", test::default_players(false)}}));
        Json resp = client.request(20, "new_game", Json(std::move(payload)));
        FIVE_CHECK(!test::resp_ok(resp) && test::error_code(resp) == "unknown_rule");
        payload["game"] = Json(test::obj({{"rule_id", Json("freestyle-gomoku")}, {"rule_version", Json(99)},
                                         {"rule_config", Json(Json::Object{})}, {"players", test::default_players(false)}}));
        resp = client.request(21, "new_game", Json(std::move(payload)));
        FIVE_CHECK(!test::resp_ok(resp) && test::error_code(resp) == "unknown_rule");
        payload["game"] = Json(test::obj({{"rule_id", Json("freestyle-gomoku")}, {"rule_version", Json(1)},
                                         {"rule_config", Json(test::obj({{"board_size", Json(9)}}))},
                                         {"players", test::default_players(false)}}));
        resp = client.request(22, "new_game", Json(std::move(payload)));
        FIVE_CHECK(!test::resp_ok(resp) && test::error_code(resp) == "invalid_config");
        payload["game"] = Json(test::obj({{"rule_id", Json("freestyle-gomoku")}, {"rule_version", Json(1)},
                                         {"rule_config", Json(test::obj({{"bogus", Json(1)}}))},
                                         {"players", test::default_players(false)}}));
        resp = client.request(23, "new_game", Json(std::move(payload)));
        FIVE_CHECK(!test::resp_ok(resp) && test::error_code(resp) == "invalid_config");
        payload["game"] = Json(test::obj({{"rule_id", Json("freestyle-gomoku")}, {"rule_config", Json(Json::Object{})},
                                         {"players", test::default_players(false)}}));
        payload["game"].as_object()["players"] = test::obj(
            {{"black", Json(test::obj({{"type", Json("human")}}))},
             {"white", Json(test::obj({{"type", Json("ai")}, {"difficulty", Json("impossible")}}))}});
        resp = client.request(24, "new_game", Json(std::move(payload)));
        FIVE_CHECK(!test::resp_ok(resp) && test::error_code(resp) == "invalid_config");
        payload["game"] = Json(test::obj({{"rule_id", Json("freestyle-gomoku")}, {"rule_config", Json(Json::Object{})},
                                         {"players", test::default_players(false)}, {"first_player", Json("white")}}));
        resp = client.request(25, "new_game", Json(std::move(payload)));
        FIVE_CHECK(!test::resp_ok(resp) && test::error_code(resp) == "invalid_config");
        payload["game"] = Json(test::obj({{"rule_id", Json("freestyle-gomoku")}, {"rule_config", Json(Json::Object{})},
                                         {"players", test::default_players(false)}, {"seed", Json("007")}}));
        resp = client.request(26, "new_game", Json(std::move(payload)));
        FIVE_CHECK(!test::resp_ok(resp) && test::error_code(resp) == "invalid_request");
        payload["game"] = Json(test::obj({{"rule_id", Json("freestyle-gomoku")}, {"rule_config", Json(Json::Object{})},
                                         {"players", test::default_players(false)},
                                         {"search", Json(test::obj({{"engine_id", Json("no-such-engine")}}))}}));
        resp = client.request(27, "new_game", Json(std::move(payload)));
        FIVE_CHECK(!test::resp_ok(resp) && test::error_code(resp) == "unknown_engine");
        payload["game"] = Json(test::obj({{"rule_id", Json("freestyle-gomoku")}, {"rule_config", Json(Json::Object{})},
                                         {"players", test::default_players(false)},
                                         {"search", Json(test::obj({{"time_limit_ms", Json(999999)}}))}}));
        resp = client.request(28, "new_game", Json(std::move(payload)));
        FIVE_CHECK(!test::resp_ok(resp) && test::error_code(resp) == "out_of_range");
        resp = client.request(29, "new_game", test::obj({{"nope", Json(1)}}));
        FIVE_CHECK(!test::resp_ok(resp) && test::error_code(resp) == "invalid_request");
        // seed max uint64 accepted & echoed in record
        payload["game"] = Json(test::obj({{"rule_id", Json("freestyle-gomoku")}, {"rule_config", Json(Json::Object{})},
                                         {"players", test::default_players(false)},
                                         {"seed", Json("18446744073709551615")}}));
        resp = client.request(30, "new_game", Json(std::move(payload)));
        FIVE_CHECK(test::resp_ok(resp));
        const std::string new_sid = test::str(state_of(resp), "session");
        Json record = test::field(test::resp_data(client.request(31, "get_record", Json(Json::Object{}), new_sid)),
                                  "record");
        FIVE_CHECK(test::str(record, "seed") == "18446744073709551615");
        FIVE_CHECK(test::u64(state_of(get_state(client, 32, new_sid)), "state_version") == 1);
    }
}

void test_g3_undo_default_and_model_fallback() {
    service::GameService service;
    test::Client client(service);
    FIVE_CHECK(test::resp_ok(client.hello()));
    // --- default undo after AI replied: human move + AI reply = 2 plies ---
    NewGame ng = new_game(client, 2, true,
                          search_obj({{"max_simulations", Json(6)},
                                      {"time_limit_ms", Json(5000)},
                                      {"threads", Json(1)},
                                      {"seed", Json("21")}}));
    FIVE_CHECK(test::resp_ok(ng.resp));
    const std::string sid = ng.session;
    FIVE_CHECK(test::u64(state_of(ng.resp), "move_count") == 0);
    FIVE_CHECK(test::resp_ok(make_move(client, 3, sid, 7, 7, 1)));
    const std::size_t ai_mark = client.mark();
    FIVE_CHECK(test::resp_ok(client.request(4, "request_ai", test::obj({{"expected_version", Json(2)}}), sid)));
    {
        Json moved;
        FIVE_CHECK(client.wait_event_after("move_made", ai_mark, &moved, nullptr, 10000));
        FIVE_CHECK(test::u64(test::field(moved, "payload"), "state_version") == 4);
        Json state = state_of(get_state(client, 5, sid));
        FIVE_CHECK(test::u64(state, "move_count") == 2);
        FIVE_CHECK(test::field(state, "move_history").as_array().size() == 2);
    }
    {
        const std::size_t mark = client.mark();
        Json resp = client.request(6, "undo", test::obj({{"expected_version", Json(4)}}), sid);
        FIVE_CHECK(test::resp_ok(resp));
        const Json data = test::resp_data(resp);
        FIVE_CHECK(test::u64(data, "applied_plies") == 2);
        FIVE_CHECK(test::u64(data, "state_version") == 5);
        const Json state = test::field(data, "state");
        FIVE_CHECK(test::u64(state, "state_version") == 5);
        FIVE_CHECK(test::u64(state, "move_count") == 0);
        FIVE_CHECK(test::str(state, "phase") == "human_turn");
        FIVE_CHECK(test::str(state, "side_to_move") == "black");
        FIVE_CHECK(test::field(state, "result").is_null());
        FIVE_CHECK(test::field(state, "active_request_id").is_null());
        Json state_evt;
        std::size_t seq = 0;
        FIVE_CHECK(client.wait_event_after("state", mark, &state_evt, &seq));
        FIVE_CHECK(test::u64(event_payload(state_evt), "state_version") == 5);
        FIVE_CHECK(test::u64(event_payload(state_evt), "move_count") == 0);
    }
    // --- default undo during AI thinking: human move not answered = 1 ply ---
    FIVE_CHECK(test::resp_ok(make_move(client, 7, sid, 7, 7, 5)));
    {
        const std::size_t mark = client.mark();
        Json resp = client.request(
            8, "request_ai",
            test::obj({{"expected_version", Json(6)},
                       {"search", Json(test::obj({{"time_limit_ms", Json(4000)},
                                                  {"max_simulations", Json(5000000)},
                                                  {"max_depth", Json(64)},
                                                  {"threads", Json(1)},
                                                  {"seed", Json("22")}}))}}),
            sid);
        FIVE_CHECK(test::resp_ok(resp));
        const std::uint64_t request_id = test::u64(test::resp_data(resp), "request_id");
        Json ai_state;
        FIVE_CHECK(client.wait_event_after("state", mark, &ai_state));
        FIVE_CHECK(test::str(event_payload(ai_state), "phase") == "ai_thinking");
        FIVE_CHECK(test::u64(event_payload(ai_state), "state_version") == 7);
        const std::size_t undo_mark = client.mark();
        resp = client.request(9, "undo", test::obj({{"expected_version", Json(7)}}), sid);
        FIVE_CHECK(test::resp_ok(resp));
        FIVE_CHECK(test::u64(test::resp_data(resp), "applied_plies") == 1);
        FIVE_CHECK(test::u64(test::resp_data(resp), "state_version") == 8);
        FIVE_CHECK(test::u64(test::field(test::resp_data(resp), "state"), "move_count") == 0);
        std::size_t resp_seq = 0;
        client.wait_resp(9, &resp_seq);
        bool cancelled_before = false;
        for (std::size_t i = undo_mark; i < resp_seq; ++i) {
            const Json line = client.inbox.at(i);
            if (test::str(line, "kind") == "evt" && test::str(line, "name") == "search_finished") {
                const Json p = event_payload(line);
                if (test::u64(p, "request_id") == request_id && test::str(p, "outcome") == "cancelled" &&
                    test::str(p, "cancel_cause") == "superseded") {
                    cancelled_before = true;
                }
            }
        }
        FIVE_CHECK(cancelled_before);
        Json state_evt;
        std::size_t seq = 0;
        FIVE_CHECK(client.wait_event_after("state", undo_mark, &state_evt, &seq));
        FIVE_CHECK(seq > resp_seq);
        FIVE_CHECK(test::str(event_payload(state_evt), "phase") == "human_turn");
        FIVE_CHECK(test::field(state_of(get_state(client, 10, sid)), "result").is_null());
    }
    // --- no human move: default undo errors clearly; explicit plies still works ---
    {
        JsonObject black;
        black["type"] = Json("ai");
        black["difficulty"] = Json("easy");
        JsonObject white;
        white["type"] = Json("ai");
        white["difficulty"] = Json("easy");
        JsonObject override_players;
        override_players["black"] = Json(std::move(black));
        override_players["white"] = Json(std::move(white));
        NewGame ai_only = new_game(client, 11, true,
                                   search_obj({{"max_simulations", Json(6)},
                                               {"time_limit_ms", Json(5000)},
                                               {"threads", Json(1)},
                                               {"seed", Json("31")}}),
                                   Json(std::move(override_players)));
        FIVE_CHECK(test::resp_ok(ai_only.resp));
        const std::string ai_sid = ai_only.session;
        FIVE_CHECK(test::str(state_of(ai_only.resp), "phase") == "ai_turn");
        const std::size_t mark = client.mark();
        FIVE_CHECK(test::resp_ok(client.request(12, "request_ai", test::obj({{"expected_version", Json(1)}}), ai_sid)));
        Json moved;
        FIVE_CHECK(client.wait_event_after("move_made", mark, &moved, nullptr, 10000));
        Json state = state_of(get_state(client, 13, ai_sid));
        FIVE_CHECK(test::u64(state, "state_version") == 3);
        FIVE_CHECK(test::u64(state, "move_count") == 1);
        FIVE_CHECK(test::str(test::field(state, "move_history").as_array()[0], "source") == "ai");
        Json resp = client.request(14, "undo", test::obj({{"expected_version", Json(3)}}), ai_sid);
        FIVE_CHECK(!test::resp_ok(resp) && test::error_code(resp) == "invalid_request");
        FIVE_CHECK(test::str(test::field(test::resp_error(resp), "details"), "reason") == "no_human_move");
        FIVE_CHECK(test::u64(state_of(get_state(client, 15, ai_sid)), "state_version") == 3);
        resp = client.request(16, "undo", test::obj({{"expected_version", Json(3)}, {"plies", Json(1)}}), ai_sid);
        FIVE_CHECK(test::resp_ok(resp));
        FIVE_CHECK(test::u64(test::resp_data(resp), "applied_plies") == 1);
        FIVE_CHECK(test::u64(test::resp_data(resp), "state_version") == 4);
        FIVE_CHECK(test::u64(test::field(test::resp_data(resp), "state"), "move_count") == 0);
        FIVE_CHECK(test::str(test::field(test::resp_data(resp), "state"), "phase") == "ai_turn");
    }
    // --- model fallback + GameRecord identity and per-move trace ---
    {
        NewGame fallback = new_game(client, 20, true,
                                    search_obj({{"model_id", Json("nn-preview")},
                                                {"max_simulations", Json(6)},
                                                {"time_limit_ms", Json(5000)},
                                                {"threads", Json(1)},
                                                {"seed", Json("41")}}));
        FIVE_CHECK(test::resp_ok(fallback.resp));
        const std::string f_sid = fallback.session;
        FIVE_CHECK(test::resp_ok(make_move(client, 21, f_sid, 7, 7, 1)));
        const std::size_t mark = client.mark();
        FIVE_CHECK(test::resp_ok(client.request(22, "request_ai", test::obj({{"expected_version", Json(2)}}), f_sid)));
        Json finished;
        FIVE_CHECK(client.wait_event_after("search_finished", mark, &finished, nullptr, 10000));
        {
            const Json p = event_payload(finished);
            FIVE_CHECK(test::str(p, "outcome") == "completed");
            const Json stats = test::field(p, "stats");
            FIVE_CHECK(test::str(stats, "engine_id") == "classic-mcts");
            FIVE_CHECK(test::field(stats, "model_id").is_null());
            FIVE_CHECK(test::boolean(stats, "fallback_used"));
            FIVE_CHECK(test::str(stats, "fallback_reason") == "model_not_found");
        }
        Json moved;
        FIVE_CHECK(client.wait_event_after("move_made", mark, &moved, nullptr, 10000));
        Json record_resp = client.request(23, "get_record", Json(Json::Object{}), f_sid);
        FIVE_CHECK(test::resp_ok(record_resp));
        const Json record = test::field(test::resp_data(record_resp), "record");
        FIVE_CHECK(test::str(record, "engine_id") == "classic-mcts");
        FIVE_CHECK(test::str(record, "engine_version") == "1.0.0");
        FIVE_CHECK(test::field(record, "evaluator_id").is_null());
        FIVE_CHECK(test::field(record, "evaluator_version").is_null());
        FIVE_CHECK(test::field(record, "model_id").is_null());
        FIVE_CHECK(test::field(record, "model_version").is_null());
        FIVE_CHECK(test::field(record, "model_sha256").is_null());
        FIVE_CHECK(test::field(record, "engine_ids").as_array().size() == 1 &&
                   test::field(record, "engine_ids").as_array()[0].as_string() == "classic-mcts");
        FIVE_CHECK(test::field(record, "model_ids").is_array() &&
                   test::field(record, "model_ids").as_array().empty());
        const Json moves = test::field(record, "moves");
        FIVE_CHECK(moves.as_array().size() == 2);
        FIVE_CHECK(test::str(moves.as_array()[0], "source") == "human");
        FIVE_CHECK(!test::has(moves.as_array()[0], "visits"));
        const Json ai_move = moves.as_array()[1];
        FIVE_CHECK(test::str(ai_move, "source") == "ai");
        FIVE_CHECK(test::field(ai_move, "visits").is_array() &&
                   !test::field(ai_move, "visits").as_array().empty());
        for (const Json& pair : test::field(ai_move, "visits").as_array()) {
            FIVE_CHECK(pair.is_array() && pair.as_array().size() == 2);
        }
        FIVE_CHECK(test::has(ai_move, "root_value"));
        FIVE_CHECK(test::u64(ai_move, "simulations") == 6);
        FIVE_CHECK(test::has(ai_move, "elapsed_ms"));
        const Json search_stats = test::field(record, "search_stats");
        FIVE_CHECK(search_stats.as_array().size() == 1);
        FIVE_CHECK(test::field(test::field(search_stats.as_array()[0], "stats"), "model_id").is_null());
        FIVE_CHECK(test::boolean(test::field(search_stats.as_array()[0], "stats"), "fallback_used"));
        Json analyze = client.request(24, "analyze", Json(Json::Object{}), f_sid);
        FIVE_CHECK(!test::resp_ok(analyze) && test::error_code(analyze) == "unsupported");
    }
}

void test_draw_full_board_and_undo() {
    // Full-board no-five coloring ((x + 2y) mod 4 < 2): Black 113, White 112.
    // The alternating move order is Black0,White0,...,Black112.
    static const std::uint32_t kMoves[225] = {
        0,   2,   1,   3,   4,   6,   5,   7,   8,   10,  9,   11,  12,  14,  13,  15,  17,  16,  18,  19,
        21,  20,  22,  23,  25,  24,  26,  27,  29,  28,  30,  32,  31,  33,  34,  36,  35,  37,  38,  40,
        39,  41,  42,  44,  43,  45,  47,  46,  48,  49,  51,  50,  52,  53,  55,  54,  56,  57,  59,  58,
        60,  62,  61,  63,  64,  66,  65,  67,  68,  70,  69,  71,  72,  74,  73,  75,  77,  76,  78,  79,
        81,  80,  82,  83,  85,  84,  86,  87,  89,  88,  90,  92,  91,  93,  94,  96,  95,  97,  98,  100,
        99,  101, 102, 104, 103, 105, 107, 106, 108, 109, 111, 110, 112, 113, 115, 114, 116, 117, 119, 118,
        120, 122, 121, 123, 124, 126, 125, 127, 128, 130, 129, 131, 132, 134, 133, 135, 137, 136, 138, 139,
        141, 140, 142, 143, 145, 144, 146, 147, 149, 148, 150, 152, 151, 153, 154, 156, 155, 157, 158, 160,
        159, 161, 162, 164, 163, 165, 167, 166, 168, 169, 171, 170, 172, 173, 175, 174, 176, 177, 179, 178,
        180, 182, 181, 183, 184, 186, 185, 187, 188, 190, 189, 191, 192, 194, 193, 195, 197, 196, 198, 199,
        201, 200, 202, 203, 205, 204, 206, 207, 209, 208, 210, 212, 211, 213, 214, 216, 215, 217, 218, 220,
        219, 221, 222, 224, 223};
    service::GameService service;
    test::Client client(service);
    FIVE_CHECK(test::resp_ok(client.hello()));
    NewGame ng = new_game(client, 2, false);
    FIVE_CHECK(test::resp_ok(ng.resp));
    const std::string sid = ng.session;
    const std::size_t mark = client.mark();
    std::uint64_t version = 1;
    std::uint64_t id = 100;
    for (const std::uint32_t idx : kMoves) {
        Json resp = make_move(client, id++, sid, idx % 15, idx / 15, version);
        if (!test::resp_ok(resp)) {
            FIVE_CHECK(false);
            break;
        }
        version = test::u64(test::resp_data(resp), "state_version");
    }
    FIVE_CHECK(version == 226);
    {
        Json over;
        FIVE_CHECK(client.wait_event_after("game_over", mark, &over));
        const Json p = event_payload(over);
        FIVE_CHECK(test::u64(p, "state_version") == 226);
        const Json result = test::field(p, "result");
        FIVE_CHECK(test::str(result, "winner") == "draw");
        FIVE_CHECK(test::str(result, "reason") == "draw");
        FIVE_CHECK(test::str(result, "draw_reason") == "full_board");
        FIVE_CHECK(test::u64(result, "state_version") == 226);
        Json state = state_of(get_state(client, id++, sid));
        FIVE_CHECK(test::str(state, "phase") == "game_over");
        FIVE_CHECK(test::u64(state, "move_count") == 225);
        FIVE_CHECK(test::field(state, "legal_moves").as_array().empty());
        FIVE_CHECK(test::str(test::field(state, "result"), "winner") == "draw");
        FIVE_CHECK(!test::resp_ok(make_move(client, id++, sid, 0, 0, 226)));
        Json rec = test::field(test::resp_data(client.request(id++, "get_record", Json(Json::Object{}), sid)), "record");
        FIVE_CHECK(test::str(test::field(rec, "result"), "winner") == "draw");
        FIVE_CHECK(test::str(test::field(rec, "result"), "reason") == "draw");
    }
    // Terminal undo for a draw uses the default G3 rule (last move is human = 1 ply).
    {
        const std::size_t undo_mark = client.mark();
        Json resp = client.request(id++, "undo", test::obj({{"expected_version", Json(226)}}), sid);
        FIVE_CHECK(test::resp_ok(resp));
        FIVE_CHECK(test::u64(test::resp_data(resp), "applied_plies") == 1);
        FIVE_CHECK(test::u64(test::resp_data(resp), "state_version") == 227);
        const Json state = test::field(test::resp_data(resp), "state");
        FIVE_CHECK(test::u64(state, "state_version") == 227);
        FIVE_CHECK(test::u64(state, "move_count") == 224);
        FIVE_CHECK(test::str(state, "phase") == "human_turn");
        FIVE_CHECK(test::str(state, "side_to_move") == "black");
        FIVE_CHECK(test::field(state, "result").is_null());
        Json state_evt;
        std::size_t seq = 0;
        FIVE_CHECK(client.wait_event_after("state", undo_mark, &state_evt, &seq));
        FIVE_CHECK(seq > 0 && test::u64(event_payload(state_evt), "state_version") == 227);
        FIVE_CHECK(test::u64(state_of(get_state(client, id++, sid)), "state_version") == 227);
    }
}

void test_two_clients_isolation() {
    service::GameService service;
    test::Client c1(service, "conn-1");
    test::Client c2(service, "conn-2");
    FIVE_CHECK(test::resp_ok(c1.hello(1)));
    FIVE_CHECK(test::resp_ok(c2.hello(1)));
    const std::string s1 = test::str(test::field(test::resp_data(c1.wait_resp(1)), "session"), "session_id");
    const std::string s2 = test::str(test::field(test::resp_data(c2.wait_resp(1)), "session"), "session_id");
    FIVE_CHECK(s1 != s2);
    NewGame g1 = new_game(c1, 2, false);
    NewGame g2 = new_game(c2, 2, false);
    FIVE_CHECK(test::resp_ok(g1.resp) && test::resp_ok(g2.resp));
    FIVE_CHECK(g1.session != g2.session);
    FIVE_CHECK(test::resp_ok(make_move(c1, 3, g1.session, 7, 7, 1)));
    FIVE_CHECK(test::resp_ok(make_move(c2, 3, g2.session, 0, 0, 1)));
    // Cross-connection session access is rejected.
    FIVE_CHECK(test::error_code(get_state(c2, 4, g1.session)) == "session_not_found");
    FIVE_CHECK(test::error_code(make_move(c2, 5, g1.session, 1, 1, 2)) == "session_not_found");
    {
        const Json st1 = state_of(get_state(c1, 4, g1.session));
        const Json st2 = state_of(get_state(c2, 6, g2.session));
        FIVE_CHECK(test::u64(st1, "state_version") == 2);
        FIVE_CHECK(test::u64(st2, "state_version") == 2);
        const Json hist1 = test::field(st1, "move_history");
        const Json hist2 = test::field(st2, "move_history");
        FIVE_CHECK(test::u64(hist1.as_array()[0], "x") == 7 && test::u64(hist1.as_array()[0], "y") == 7);
        FIVE_CHECK(test::u64(hist2.as_array()[0], "x") == 0 && test::u64(hist2.as_array()[0], "y") == 0);
    }
    // Events from one connection never leak into another inbox.
    for (const Json& line : c1.inbox.snapshot()) {
        if (test::str(line, "kind") == "resp" && !test::resp_ok(line)) continue;
        const Json* session = test::find(line, "session");
        if (session != nullptr && session->is_string()) {
            FIVE_CHECK(session->as_string() == s1 || session->as_string() == g1.session);
        }
    }
    for (const Json& line : c2.inbox.snapshot()) {
        if (test::str(line, "kind") == "resp" && !test::resp_ok(line)) continue;
        const Json* session = test::find(line, "session");
        if (session != nullptr && session->is_string()) {
            FIVE_CHECK(session->as_string() == s2 || session->as_string() == g2.session);
        }
    }
    // One client's new_game does not affect the other.
    NewGame g1b = new_game(c1, 6, false);
    FIVE_CHECK(test::resp_ok(g1b.resp));
    FIVE_CHECK(test::u64(state_of(get_state(c2, 7, g2.session)), "state_version") == 2);
    FIVE_CHECK(test::resp_ok(make_move(c2, 8, g2.session, 1, 1, 2)));
    FIVE_CHECK(test::error_code(get_state(c1, 8, g1.session)) == "session_not_found");
}

}  // namespace

int main() {
    try {
        test_handshake_and_envelopes();
        test_new_game_move_undo_record();
        test_ai_hint_cancel_supersede();
        test_set_options_and_validation();
        test_g3_undo_default_and_model_fallback();
        test_draw_full_board_and_undo();
        test_two_clients_isolation();
    } catch (const std::exception& e) {
        std::fprintf(stderr, "FATAL: %s\n", e.what());
        return 2;
    }
    if (five::test::failures != 0) {
        std::fprintf(stderr, "service_protocol_test FAILED: %d check(s)\n", five::test::failures);
        return 1;
    }
    std::printf("service_protocol_test PASS\n");
    return 0;
}
