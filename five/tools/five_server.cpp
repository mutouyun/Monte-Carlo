// P2 five protocol v1 server (stdio NDJSON + localhost WebSocket).
//
// Usage:
//   five_server [--transport stdio|ws] [--port N] [--eof-grace-ms N]
// stdio: reads one JSON envelope per line on stdin; writes responses/events
//        to stdout; on stdin EOF waits up to --eof-grace-ms (default 5000 ms) for
//        active searches to finish, then cancels any remaining search and exits.
//        Local gateways closing a sidecar can pass --eof-grace-ms 0 for immediate
//        cancellation/reap.
// ws:    listens on 127.0.0.1:N (0 = ephemeral), prints
//        "FIVE_WS_LISTENING port=<N>" and serves until stdin EOF / Ctrl+C.
// No TLS, no auth: local play/development transport only (see docs).
#include <atomic>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

#include "five/service/game_service.hpp"
#include "five/service/ws_server.hpp"

namespace {

struct StdioSink {
    std::mutex mutex;
};

}  // namespace

int main(int argc, char** argv) {
    std::string transport = "stdio";
    unsigned port = 0;
    unsigned long long eof_grace_ms = 5000;
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--transport" && i + 1 < argc) {
            transport = argv[++i];
        } else if (arg == "--port" && i + 1 < argc) {
            port = static_cast<unsigned>(std::strtoul(argv[++i], nullptr, 10));
        } else if (arg == "--eof-grace-ms" && i + 1 < argc) {
            const char* text = argv[++i];
            char* end = nullptr;
            errno = 0;
            eof_grace_ms = std::strtoull(text, &end, 10);
            if (errno != 0 || end == text || *end != '\0' || eof_grace_ms > 600000) {
                std::fprintf(stderr, "invalid --eof-grace-ms (expected 0..600000): %s\n", text);
                return 2;
            }
        } else if (arg == "--help" || arg == "-h") {
            std::printf("five_server [--transport stdio|ws] [--port N] [--eof-grace-ms N]\n");
            return 0;
        } else {
            std::fprintf(stderr, "unknown argument: %s\n", arg.c_str());
            return 2;
        }
    }
    if (transport != "stdio" && transport != "ws") {
        std::fprintf(stderr, "unsupported transport: %s\n", transport.c_str());
        return 2;
    }
    five::service::GameService service;
    if (transport == "stdio") {
        StdioSink sink_state;
        auto sink = [&sink_state](const std::string& line) {
            std::lock_guard<std::mutex> lock(sink_state.mutex);
            std::fwrite(line.data(), 1, line.size(), stdout);
            std::fputc('\n', stdout);
            std::fflush(stdout);
        };
        five::service::ProtocolConnection connection(service, sink);
        std::string line;
        while (std::getline(std::cin, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (line.empty()) continue;
            connection.handle_line(line);
        }
        service.wait_until_idle(static_cast<int>(eof_grace_ms));
        connection.on_disconnect();
        return 0;
    }
#ifdef _WIN32
    five::service::WebSocketServer server(service);
    std::string error;
    if (!server.start(static_cast<std::uint16_t>(port), &error)) {
        std::fprintf(stderr, "five_server: websocket start failed: %s\n", error.c_str());
        return 1;
    }
    std::printf("FIVE_WS_LISTENING port=%u\n", static_cast<unsigned>(server.port()));
    std::fflush(stdout);
    std::string line;
    while (std::getline(std::cin, line)) {
        // stdin is only a lifetime knob in ws mode; protocol traffic goes over WS.
    }
    server.stop();
    return 0;
#else
    std::fprintf(stderr, "five_server: websocket transport is implemented on Windows in P2\n");
    return 1;
#endif
}
