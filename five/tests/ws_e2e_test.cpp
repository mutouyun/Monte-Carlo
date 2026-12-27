// P2 WebSocket E2E test (Windows Winsock): real localhost server + minimal
// RFC6455 client. Two clients, handshake, text frames (incl. extended length),
// async search events, unknown fields, malformed JSON, session isolation.
#include <winsock2.h>
#include <ws2tcpip.h>

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <functional>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include "five/service/game_service.hpp"
#include "five/service/ws_server.hpp"
#include "p2_test_client.hpp"

using namespace five;
using five::test::Json;
using five::test::JsonArray;
using five::test::JsonObject;

namespace {

std::string send_all(SOCKET sock, const std::string& data) {
    std::size_t sent = 0;
    while (sent < data.size()) {
        const int n = ::send(sock, data.data() + sent, static_cast<int>(data.size() - sent), 0);
        if (n <= 0) throw std::runtime_error("send failed");
        sent += static_cast<std::size_t>(n);
    }
    return "";
}

bool recv_exact(SOCKET sock, char* data, std::size_t size) {
    std::size_t got = 0;
    while (got < size) {
        const int n = ::recv(sock, data + got, static_cast<int>(size - got), 0);
        if (n <= 0) return false;
        got += static_cast<std::size_t>(n);
    }
    return true;
}

class WsClient {
public:
    WsClient(std::uint16_t port) : port_(port) {
        sock_ = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (sock_ == INVALID_SOCKET) throw std::runtime_error("socket failed");
        const DWORD timeout_ms = 12000;
        setsockopt(sock_, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&timeout_ms), sizeof(timeout_ms));
        setsockopt(sock_, SOL_SOCKET, SO_SNDTIMEO, reinterpret_cast<const char*>(&timeout_ms), sizeof(timeout_ms));
        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_port = htons(port);
        ::inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr);
        if (::connect(sock_, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0) {
            ::closesocket(sock_);
            throw std::runtime_error("connect failed");
        }
        const std::string request =
            "GET / HTTP/1.1\r\nHost: 127.0.0.1\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
            "Sec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\nSec-WebSocket-Version: 13\r\n\r\n";
        send_all(sock_, request);
        std::string response;
        char buffer[1024];
        while (response.find("\r\n\r\n") == std::string::npos) {
            const int n = ::recv(sock_, buffer, sizeof(buffer), 0);
            if (n <= 0) throw std::runtime_error("handshake recv failed");
            response.append(buffer, static_cast<std::size_t>(n));
        }
        if (response.rfind("HTTP/1.1 101", 0) != 0) throw std::runtime_error("handshake not 101: " + response);
        // RFC 6455 sample key/accept pair.
        if (response.find("Sec-WebSocket-Accept: s3pPLMBiTxaQ9kYGzzhZRbK+xOo=") == std::string::npos) {
            throw std::runtime_error("handshake accept mismatch");
        }
    }
    ~WsClient() {
        if (sock_ != INVALID_SOCKET) {
            try {
                close_frame();
            } catch (...) {
            }
            ::shutdown(sock_, SD_BOTH);
            ::closesocket(sock_);
        }
    }
    WsClient(const WsClient&) = delete;
    WsClient& operator=(const WsClient&) = delete;

    void send_text(const std::string& text) {
        std::string frame;
        frame.push_back(static_cast<char>(0x81));
        const std::size_t n = text.size();
        if (n < 126) {
            frame.push_back(static_cast<char>(0x80 | n));
        } else if (n <= 0xFFFF) {
            frame.push_back(static_cast<char>(0x80 | 126));
            frame.push_back(static_cast<char>((n >> 8) & 0xFF));
            frame.push_back(static_cast<char>(n & 0xFF));
        } else {
            frame.push_back(static_cast<char>(0x80 | 127));
            for (int i = 7; i >= 0; --i) frame.push_back(static_cast<char>((static_cast<std::uint64_t>(n) >> (i * 8)) & 0xFF));
        }
        const unsigned char mask[4] = {0x12, 0x34, 0x56, 0x78};
        frame.append(reinterpret_cast<const char*>(mask), 4);
        for (std::size_t i = 0; i < text.size(); ++i) {
            frame.push_back(static_cast<char>(static_cast<unsigned char>(text[i]) ^ mask[i % 4]));
        }
        send_all(sock_, frame);
    }
    bool recv_text(std::string& out) {
        for (;;) {
            unsigned char header[2];
            if (!recv_exact(sock_, reinterpret_cast<char*>(header), 2)) return false;
            const unsigned opcode = header[0] & 0x0F;
            const bool masked = (header[1] & 0x80) != 0;
            std::uint64_t length = header[1] & 0x7F;
            if (length == 126) {
                unsigned char ext[2];
                if (!recv_exact(sock_, reinterpret_cast<char*>(ext), 2)) return false;
                length = (static_cast<std::uint64_t>(ext[0]) << 8) | ext[1];
            } else if (length == 127) {
                unsigned char ext[8];
                if (!recv_exact(sock_, reinterpret_cast<char*>(ext), 8)) return false;
                length = 0;
                for (int i = 0; i < 8; ++i) length = (length << 8) | ext[i];
            }
            if (length > 8u * 1024u * 1024u) return false;
            unsigned char mask[4]{};
            if (masked && !recv_exact(sock_, reinterpret_cast<char*>(mask), 4)) return false;
            std::string payload(static_cast<std::size_t>(length), '\0');
            if (length > 0 && !recv_exact(sock_, payload.data(), static_cast<std::size_t>(length))) return false;
            if (masked) {
                for (std::size_t i = 0; i < payload.size(); ++i) {
                    payload[i] = static_cast<char>(static_cast<unsigned char>(payload[i]) ^ mask[i % 4]);
                }
            }
            if (opcode == 0x8) return false;
            if (opcode == 0x9) {
                // pong
                std::string pong;
                pong.push_back(static_cast<char>(0x8A));
                pong.push_back(static_cast<char>(0x80 | payload.size()));
                const unsigned char pmask[4] = {1, 2, 3, 4};
                pong.append(reinterpret_cast<const char*>(pmask), 4);
                for (std::size_t i = 0; i < payload.size(); ++i) {
                    pong.push_back(static_cast<char>(static_cast<unsigned char>(payload[i]) ^ pmask[i % 4]));
                }
                send_all(sock_, pong);
                continue;
            }
            if (opcode == 0x1) {
                out = payload;
                return true;
            }
            // ignore pong / others
        }
    }
    Json recv_envelope() {
        std::string text;
        if (!recv_text(text)) throw std::runtime_error("recv frame failed");
        Json j;
        std::string error;
        if (!Json::parse(text, j, error)) throw std::runtime_error("bad JSON from server: " + text);
        return j;
    }
    Json wait_pred(std::function<bool(const Json&)> pred) {
        for (;;) {
            Json j = recv_envelope();
            if (pred(j)) return j;
        }
    }
    Json wait_resp(std::uint64_t id) {
        return wait_pred([id](const Json& j) {
            if (test::str(j, "kind") != "resp") return false;
            const Json* v = j.find("id");
            return v != nullptr && v->is_integer() && !v->is_signed_integer() && v->as_uint64() == id;
        });
    }
    Json wait_evt(const std::string& name) {
        return wait_pred([&](const Json& j) {
            return test::str(j, "kind") == "evt" && test::str(j, "name") == name;
        });
    }
    void send_cmd(std::uint64_t id, const std::string& name, Json payload, const std::string& session = "") {
        JsonObject env;
        env["v"] = Json(1);
        env["kind"] = Json("cmd");
        env["id"] = Json(id);
        env["name"] = Json(name);
        if (!session.empty()) env["session"] = Json(session);
        env["payload"] = std::move(payload);
        send_text(Json(std::move(env)).dump());
    }
    void close_frame() {
        std::string frame;
        frame.push_back(static_cast<char>(0x88));
        frame.push_back(static_cast<char>(0x80));
        const char mask[4] = {1, 2, 3, 4};
        frame.append(mask, 4);
        send_all(sock_, frame);
    }

private:
    SOCKET sock_ = INVALID_SOCKET;
    std::uint16_t port_ = 0;
};

Json hello_payload() {
    JsonObject client;
    client["name"] = Json("ws-e2e");
    client["version"] = Json("1.0");
    JsonObject payload;
    payload["protocol_version"] = Json("1.0");
    payload["client"] = Json(std::move(client));
    payload["capabilities"] = test::arr({Json("thinking_candidates"), Json("search_stats"), Json("legal_moves"),
                                          Json("winning_cells"), Json("undo"), Json("hint"), Json("record"),
                                          Json("set_options_search")});
    return Json(std::move(payload));
}

}  // namespace

int main() {
    WSADATA wsa{};
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
        std::fprintf(stderr, "WSAStartup failed\n");
        return 2;
    }
    try {
        service::GameService service;
        service::WebSocketServer server(service);
        std::string error;
        if (!server.start(0, &error)) {
            std::fprintf(stderr, "server start failed: %s\n", error.c_str());
            return 2;
        }
        FIVE_CHECK(server.port() != 0);
        {
            WsClient c1(server.port());
            WsClient c2(server.port());
            c1.send_cmd(1, "hello", hello_payload());
            Json resp = c1.wait_resp(1);
            FIVE_CHECK(test::resp_ok(resp));
            const std::string s1 = test::str(test::field(test::resp_data(resp), "session"), "session_id");
            c2.send_cmd(1, "hello", hello_payload());
            resp = c2.wait_resp(1);
            FIVE_CHECK(test::resp_ok(resp));
            const std::string s2 = test::str(test::field(test::resp_data(resp), "session"), "session_id");
            FIVE_CHECK(s1 != s2);
            FIVE_CHECK(test::str(test::resp_data(resp), "protocol_version") == "1.0");

            // c1 new_game both human, make a move.
            JsonObject new_game_payload;
            new_game_payload["game"] = test::make_game_spec(false);
            c1.send_cmd(2, "new_game", Json(std::move(new_game_payload)));
            resp = c1.wait_resp(2);
            FIVE_CHECK(test::resp_ok(resp));
            const std::string g1 = test::str(test::field(test::resp_data(resp), "state"), "session");
            JsonObject move;
            move["x"] = Json(7);
            move["y"] = Json(7);
            move["expected_version"] = Json(1);
            c1.send_cmd(3, "make_move", Json(std::move(move)), g1);
            resp = c1.wait_resp(3);
            FIVE_CHECK(test::resp_ok(resp));
            FIVE_CHECK(test::u64(test::resp_data(resp), "state_version") == 2);

            // c2 cannot access c1's session over WS.
            c2.send_cmd(2, "get_state", Json(Json::Object{}), g1);
            resp = c2.wait_resp(2);
            FIVE_CHECK(!test::resp_ok(resp) && test::error_code(resp) == "session_not_found");
            // c2 own game unaffected.
            JsonObject c2_game;
            c2_game["game"] = test::make_game_spec(false);
            c2.send_cmd(3, "new_game", Json(std::move(c2_game)));
            resp = c2.wait_resp(3);
            FIVE_CHECK(test::resp_ok(resp));
            const std::string g2 = test::str(test::field(test::resp_data(resp), "state"), "session");
            FIVE_CHECK(test::u64(test::field(test::resp_data(resp), "state"), "state_version") == 1);
            FIVE_CHECK(g2 != g1);

            // Extended-length client frame (>125 bytes) with unknown fields ignored.
            {
                std::string filler(300, 'x');
                c2.send_cmd(4, "get_state", test::obj({{"future_payload", Json(filler)}}), g2);
                resp = c2.wait_resp(4);
                FIVE_CHECK(test::resp_ok(resp));
                FIVE_CHECK(test::str(test::field(test::resp_data(resp), "state"), "phase") == "human_turn");
            }
            // Malformed JSON frame -> error event, connection still usable.
            {
                c2.send_text("{not json");
                Json err = c2.wait_evt("error");
                FIVE_CHECK(test::str(test::field(err, "payload"), "code") == "parse_error");
                c2.send_cmd(5, "get_state", Json(Json::Object{}), g2);
                FIVE_CHECK(test::resp_ok(c2.wait_resp(5)));
            }
            // Async AI search on c1 while c2 keeps working.
            {
                JsonObject search;
                search["max_simulations"] = Json(20);
                search["threads"] = Json(1);
                search["seed"] = Json("7");
                search["time_limit_ms"] = Json(5000);
                JsonObject search_wrap;
                search_wrap["search"] = Json(std::move(search));
                JsonObject ai_game;
                ai_game["game"] = test::make_game_spec(true, Json(std::move(search)));
                c1.send_cmd(4, "new_game", Json(std::move(ai_game)));
                resp = c1.wait_resp(4);
                FIVE_CHECK(test::resp_ok(resp));
                const std::string g3 = test::str(test::field(test::resp_data(resp), "state"), "session");
                JsonObject m;
                m["x"] = Json(7);
                m["y"] = Json(7);
                m["expected_version"] = Json(1);
                c1.send_cmd(5, "make_move", Json(std::move(m)), g3);
                FIVE_CHECK(test::resp_ok(c1.wait_resp(5)));
                JsonObject ai;
                ai["expected_version"] = Json(2);
                c1.send_cmd(6, "request_ai", Json(std::move(ai)), g3);
                FIVE_CHECK(test::resp_ok(c1.wait_resp(6)));
                // While c1's AI search is running, c2 can still use the service.
                c2.send_cmd(6, "get_state", Json(Json::Object{}), g2);
                FIVE_CHECK(test::resp_ok(c2.wait_resp(6)));
                Json finished = c1.wait_evt("search_finished");
                FIVE_CHECK(test::str(test::field(finished, "payload"), "outcome") == "completed");
                FIVE_CHECK(test::str(test::field(test::field(finished, "payload"), "stats"), "engine_id") ==
                           "classic-mcts");
                Json moved = c1.wait_evt("move_made");
                FIVE_CHECK(test::str(test::field(test::field(moved, "payload"), "move"), "source") == "ai");
                Json state_evt = c1.wait_evt("state");
                FIVE_CHECK(test::u64(test::field(state_evt, "payload"), "state_version") == 4);
                FIVE_CHECK(test::str(test::field(state_evt, "payload"), "phase") == "human_turn");
            }
        }
        server.stop();
        FIVE_CHECK(server.port() != 0);
        std::this_thread::sleep_for(std::chrono::milliseconds(30));
    } catch (const std::exception& e) {
        std::fprintf(stderr, "FATAL: %s\n", e.what());
        WSACleanup();
        return 2;
    }
    WSACleanup();
    if (five::test::failures != 0) {
        std::fprintf(stderr, "ws_e2e_test FAILED: %d check(s)\n", five::test::failures);
        return 1;
    }
    std::printf("ws_e2e_test PASS\n");
    return 0;
}
