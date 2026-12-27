// P2 concurrency / cancellation / restart / disconnect stress (Windows TSAN
// unavailable equivalent checks; see docs/p2-service-protocol/benchmark-and-robustness.md).
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <memory>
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

Json slow_search(std::uint64_t seed, std::uint32_t threads = 2) {
    return test::obj({{"time_limit_ms", Json(4000)},
                      {"max_simulations", Json(5000000)},
                      {"max_depth", Json(64)},
                      {"threads", Json(threads)},
                      {"seed", Json(std::to_string(seed))}});
}

Json game_spec_ai(Json search, bool white_ai = true) {
    JsonObject black;
    black["type"] = Json("human");
    JsonObject white;
    white["type"] = Json(white_ai ? "ai" : "human");
    if (white_ai) white["difficulty"] = Json("easy");
    JsonObject players;
    players["black"] = Json(std::move(black));
    players["white"] = Json(std::move(white));
    return test::make_game_spec(white_ai, std::move(search), Json(std::move(players)));
}

void test_concurrent_searches_and_cancel() {
    service::GameService service;
    test::Client c1(service, "cc-1");
    test::Client c2(service, "cc-2");
    FIVE_CHECK(test::resp_ok(c1.hello()));
    FIVE_CHECK(test::resp_ok(c2.hello()));
    auto start_ai_game = [&](test::Client& client, std::uint64_t id, std::uint64_t seed, std::string* session,
                             std::uint64_t* request_id) {
        JsonObject payload;
        payload["game"] = game_spec_ai(slow_search(seed, 2));
        Json resp = client.request(id, "new_game", Json(std::move(payload)));
        if (!test::resp_ok(resp)) return false;
        *session = test::str(test::field(test::resp_data(resp), "state"), "session");
        JsonObject move;
        move["x"] = Json(7);
        move["y"] = Json(7);
        move["expected_version"] = Json(1);
        resp = client.request(id + 1, "make_move", Json(std::move(move)), *session);
        if (!test::resp_ok(resp)) return false;
        const std::size_t mark = client.mark();
        JsonObject request_ai;
        request_ai["expected_version"] = Json(2);
        resp = client.request(id + 2, "request_ai", Json(std::move(request_ai)), *session);
        if (!test::resp_ok(resp)) return false;
        *request_id = test::u64(test::resp_data(resp), "request_id");
        Json state;
        if (!client.wait_event_after("state", mark, &state)) return false;
        return test::str(test::field(state, "payload"), "phase") == "ai_thinking";
    };
    std::string s1, s2;
    std::uint64_t r1 = 0, r2 = 0;
    FIVE_CHECK(start_ai_game(c1, 10, 1001, &s1, &r1));
    FIVE_CHECK(start_ai_game(c2, 10, 2002, &s2, &r2));
    FIVE_CHECK(s1 != s2);
    // Both searches are concurrently active in their own sessions.
    {
        Json st1, st2;
        FIVE_CHECK(c1.wait_event_after("state", 0, &st1));
        // Query state directly.
        JsonObject empty;
        Json r = c1.request(20, "get_state", Json(empty), s1);
        FIVE_CHECK(test::resp_ok(r));
        FIVE_CHECK(test::str(test::field(test::resp_data(r), "state"), "phase") == "ai_thinking");
        FIVE_CHECK(test::u64(test::field(test::resp_data(r), "state"), "active_request_id") == r1);
        r = c2.request(20, "get_state", Json(empty), s2);
        FIVE_CHECK(test::resp_ok(r));
        FIVE_CHECK(test::str(test::field(test::resp_data(r), "state"), "phase") == "ai_thinking");
        FIVE_CHECK(test::u64(test::field(test::resp_data(r), "state"), "active_request_id") == r2);
        (void)st1;
        (void)st2;
    }
    // Cancel client 1 only; it returns to ai_turn without a move, client 2 completes normally.
    {
        const std::size_t mark = c1.mark();
        Json resp = c1.request(21, "cancel", test::obj({{"request_id", Json(r1)}}), s1);
        FIVE_CHECK(test::resp_ok(resp) && test::boolean(test::resp_data(resp), "cancelled"));
        Json finished;
        FIVE_CHECK(c1.wait_event_after("search_finished", mark, &finished));
        const Json p = test::field(finished, "payload");
        FIVE_CHECK(test::u64(p, "request_id") == r1);
        FIVE_CHECK(test::str(p, "outcome") == "cancelled");
        FIVE_CHECK(test::str(p, "cancel_cause") == "user");
        Json st = test::field(test::resp_data(c1.request(22, "get_state", Json(Json::Object{}), s1)), "state");
        FIVE_CHECK(test::str(st, "phase") == "ai_turn");
        FIVE_CHECK(test::field(st, "move_history").as_array().size() == 1);
    }
    {
        Json finished;
        FIVE_CHECK(c2.wait_event_after("search_finished", 0, &finished, nullptr, 8000));
        const Json p = test::field(finished, "payload");
        FIVE_CHECK(test::u64(p, "request_id") == r2);
        FIVE_CHECK(test::str(p, "outcome") == "completed");
        FIVE_CHECK(test::str(p, "stop_reason") == "time_limit" || test::str(p, "stop_reason") == "max_depth");
        Json st = test::field(test::resp_data(c2.request(21, "get_state", Json(Json::Object{}), s2)), "state");
        FIVE_CHECK(test::str(st, "phase") == "human_turn");
        FIVE_CHECK(test::field(st, "move_history").as_array().size() == 2);
    }
}

void test_parallel_sessions_stress() {
    service::GameService service;
    constexpr int kThreads = 4;
    constexpr int kIterations = 2;
    std::atomic<int> failures{0};
    std::vector<std::thread> threads;
    for (int t = 0; t < kThreads; ++t) {
        threads.emplace_back([&, t] {
            try {
                test::Client client(service);
                if (!test::resp_ok(client.hello(1))) {
                    ++failures;
                    return;
                }
                std::uint64_t id = 2;
                for (int i = 0; i < kIterations; ++i) {
                    const std::string seed = std::to_string(1000 + t * 100 + i);
                    JsonObject search;
                    search["max_simulations"] = Json(40);
                    search["threads"] = Json(2);
                    search["seed"] = Json(seed);
                    search["time_limit_ms"] = Json(5000);
                    search["max_depth"] = Json(32);
                    JsonObject payload;
                    payload["game"] = game_spec_ai(Json(std::move(search)));
                    Json resp = client.request(id++, "new_game", Json(std::move(payload)));
                    if (!test::resp_ok(resp)) {
                        ++failures;
                        return;
                    }
                    const std::string session = test::str(test::field(test::resp_data(resp), "state"), "session");
                    JsonObject move;
                    move["x"] = Json(7);
                    move["y"] = Json(7);
                    move["expected_version"] = Json(1);
                    resp = client.request(id++, "make_move", Json(std::move(move)), session);
                    if (!test::resp_ok(resp)) {
                        ++failures;
                        return;
                    }
                    const std::size_t mark = client.mark();
                    JsonObject request_ai;
                    request_ai["expected_version"] = Json(2);
                    resp = client.request(id++, "request_ai", Json(std::move(request_ai)), session);
                    if (!test::resp_ok(resp)) {
                        ++failures;
                        return;
                    }
                    const std::uint64_t request_id = test::u64(test::resp_data(resp), "request_id");
                    Json finished;
                    if (!client.wait_event_after("search_finished", mark, &finished, nullptr, 15000)) {
                        ++failures;
                        return;
                    }
                    const Json fp = test::field(finished, "payload");
                    if (test::u64(fp, "request_id") != request_id ||
                        test::str(fp, "outcome") != "completed") {
                        ++failures;
                        return;
                    }
                    resp = client.request(id++, "get_state", Json(Json::Object{}), session);
                    if (!test::resp_ok(resp)) {
                        ++failures;
                        return;
                    }
                    const Json state = test::field(test::resp_data(resp), "state");
                    if (test::field(state, "move_history").as_array().size() != 2 ||
                        test::u64(state, "state_version") != 4 || test::str(state, "phase") != "human_turn") {
                        ++failures;
                        return;
                    }
                }
            } catch (...) {
                ++failures;
            }
        });
    }
    for (auto& thread : threads) thread.join();
    FIVE_CHECK(failures.load() == 0);
    FIVE_CHECK(service.wait_until_idle(3000));
}

void test_disconnect_during_thinking() {
    service::GameService service;
    {
        test::Client client(service);
        FIVE_CHECK(test::resp_ok(client.hello()));
        JsonObject payload;
        payload["game"] = game_spec_ai(slow_search(555, 2));
        Json resp = client.request(2, "new_game", Json(std::move(payload)));
        FIVE_CHECK(test::resp_ok(resp));
        const std::string session = test::str(test::field(test::resp_data(resp), "state"), "session");
        JsonObject move;
        move["x"] = Json(7);
        move["y"] = Json(7);
        move["expected_version"] = Json(1);
        FIVE_CHECK(test::resp_ok(client.request(3, "make_move", Json(std::move(move)), session)));
        const std::size_t mark = client.mark();
        JsonObject request_ai;
        request_ai["expected_version"] = Json(2);
        FIVE_CHECK(test::resp_ok(client.request(4, "request_ai", Json(std::move(request_ai)), session)));
        Json state;
        FIVE_CHECK(client.wait_event_after("state", mark, &state));
        FIVE_CHECK(test::str(test::field(state, "payload"), "phase") == "ai_thinking");
        // Client destructor -> ProtocolConnection::on_disconnect cancels & waits.
    }
    FIVE_CHECK(service.wait_until_idle(3000));
    // Service is still healthy after a disconnect mid-search.
    test::Client fresh(service);
    FIVE_CHECK(test::resp_ok(fresh.hello()));
    JsonObject search;
    search["max_simulations"] = Json(10);
    search["threads"] = Json(1);
    search["seed"] = Json("42");
    search["time_limit_ms"] = Json(5000);
    JsonObject payload;
    payload["game"] = game_spec_ai(Json(std::move(search)));
    Json resp = fresh.request(2, "new_game", Json(std::move(payload)));
    FIVE_CHECK(test::resp_ok(resp));
    const std::string session = test::str(test::field(test::resp_data(resp), "state"), "session");
    JsonObject move;
    move["x"] = Json(7);
    move["y"] = Json(7);
    move["expected_version"] = Json(1);
    FIVE_CHECK(test::resp_ok(fresh.request(3, "make_move", Json(std::move(move)), session)));
    const std::size_t mark = fresh.mark();
    JsonObject request_ai;
    request_ai["expected_version"] = Json(2);
    FIVE_CHECK(test::resp_ok(fresh.request(4, "request_ai", Json(std::move(request_ai)), session)));
    Json moved;
    FIVE_CHECK(fresh.wait_event_after("move_made", mark, &moved));
    FIVE_CHECK(test::u64(test::field(moved, "payload"), "state_version") == 4);
}

void test_restart_cancel_loop() {
    service::GameService service;
    test::Client client(service);
    FIVE_CHECK(test::resp_ok(client.hello()));
    std::uint64_t id = 2;
    for (int i = 0; i < 8; ++i) {
        JsonObject search = slow_search(9000 + i, 2).as_object();
        search["max_simulations"] = Json(60);
        search["max_depth"] = Json(32);
        JsonObject payload;
        payload["game"] = game_spec_ai(Json(std::move(search)));
        Json resp = client.request(id++, "new_game", Json(std::move(payload)));
        FIVE_CHECK(test::resp_ok(resp));
        const std::string session = test::str(test::field(test::resp_data(resp), "state"), "session");
        JsonObject move;
        move["x"] = Json(7);
        move["y"] = Json(7);
        move["expected_version"] = Json(1);
        FIVE_CHECK(test::resp_ok(client.request(id++, "make_move", Json(std::move(move)), session)));
        const std::size_t mark = client.mark();
        JsonObject request_ai;
        request_ai["expected_version"] = Json(2);
        FIVE_CHECK(test::resp_ok(client.request(id++, "request_ai", Json(std::move(request_ai)), session)));
        if (i % 2 == 0) {
            Json cancel = client.request(id++, "cancel", test::obj({{"all", Json(true)}}), session);
            FIVE_CHECK(test::resp_ok(cancel));
        } else {
            Json undo = client.request(id++, "undo", test::obj({{"expected_version", Json(3)}, {"plies", Json(1)}}),
                                       session);
            FIVE_CHECK(test::resp_ok(undo));
        }
        Json finished;
        FIVE_CHECK(client.wait_event_after("search_finished", mark, &finished, nullptr, 10000));
        FIVE_CHECK(test::str(test::field(finished, "payload"), "outcome") == "cancelled");
    }
    // Wait for any straggler events to be drained, then the service must be idle.
    FIVE_CHECK(service.wait_until_idle(3000));
    Json state = test::field(test::resp_data(client.request(id++, "get_state", Json(Json::Object{}))), "state");
    FIVE_CHECK(test::str(state, "phase") == "human_turn");
}

}  // namespace

int main() {
    try {
        test_concurrent_searches_and_cancel();
        test_parallel_sessions_stress();
        test_disconnect_during_thinking();
        test_restart_cancel_loop();
    } catch (const std::exception& e) {
        std::fprintf(stderr, "FATAL: %s\n", e.what());
        return 2;
    }
    if (five::test::failures != 0) {
        std::fprintf(stderr, "service_concurrency_test FAILED: %d check(s)\n", five::test::failures);
        return 1;
    }
    std::printf("service_concurrency_test PASS\n");
    return 0;
}
