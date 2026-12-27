#pragma once

#include <cstdint>
#include <memory>
#include <string>

#include "five/service/game_service.hpp"

namespace five::service {

// Minimal localhost WebSocket server (RFC 6455 text frames, no TLS, no
// external dependencies) bound to 127.0.0.1. Each accepted connection gets its
// own ProtocolConnection; every JSON text frame is one protocol envelope.
// Headers/JSON are UTF-8; Origin check is intentionally not enforced in P2
// (local-only, see docs; auth/token is out of scope). No detached threads.
class WebSocketServer {
public:
    explicit WebSocketServer(GameService& service);
    ~WebSocketServer();
    WebSocketServer(const WebSocketServer&) = delete;
    WebSocketServer& operator=(const WebSocketServer&) = delete;

    // port == 0 chooses an ephemeral port (query port() after start()).
    bool start(std::uint16_t port, std::string* error = nullptr);
    std::uint16_t port() const noexcept;
    void stop();

    struct Impl;

private:
    std::unique_ptr<Impl> impl_;
};

}  // namespace five::service
