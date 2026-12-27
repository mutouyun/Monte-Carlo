#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "five/search/engine_registry.hpp"
#include "five/service/model_registry.hpp"
#include "five/service/search_resolution.hpp"

namespace five::service {

struct ServiceOptions {
    std::string server_name = "five";
    std::string server_version = "0.2.0";
    std::string protocol_version = "1.0";
    std::string app_version = "0.2.0";
    SearchLimits limits = default_search_limits();
    std::vector<DifficultyPreset> difficulties = default_difficulties();
    std::string default_rule_id = "freestyle-gomoku";
    std::uint32_t default_rule_version = 1;
    std::string default_difficulty = "medium";
    // Optional injected registries (must outlive the service). Null -> builtin.
    const search::EngineRegistry* engine_registry = nullptr;
    const ModelRegistry* model_registry = nullptr;
    std::uint32_t search_default_time_ms = 1000;
};

// Thread-safe application service: owns sessions (GameSession), per-session
// state_version, server-issued search request ids, SearchJob worker threads
// (joined by a reaper & at shutdown; never detached), and event emission via
// ProtocolConnection sinks. GameService itself has no I/O: transports
// (stdio/WebSocket) sit above ProtocolConnection.
class GameService {
public:
    explicit GameService(ServiceOptions options = {});
    ~GameService();
    GameService(const GameService&) = delete;
    GameService& operator=(const GameService&) = delete;

    ServiceOptions& mutable_options() noexcept { return options_; }
    const ServiceOptions& options() const noexcept { return options_; }
    // Waits until no session has an active search (bounded by timeout_ms).
    // Returns true when idle; used by transports to drain async searches on
    // stdin EOF before disconnecting.
    bool wait_until_idle(int timeout_ms = 5000) const;

    struct Impl;
    Impl& impl() noexcept { return *impl_; }

private:
    ServiceOptions options_;
    std::unique_ptr<Impl> impl_;
};

// One client connection speaking protocol v1. handle_line() accepts one JSON
// envelope per line, invokes the service, and sends the response/events via
// the thread-safe sink in protocol order. Search progress/completion events are
// emitted asynchronously from service worker threads. The sink must be safe to
// call from multiple threads.
class ProtocolConnection {
public:
    using LineSink = std::function<void(const std::string&)>;

    ProtocolConnection(GameService& service, LineSink sink, std::string connection_id = {});
    ~ProtocolConnection();
    ProtocolConnection(const ProtocolConnection&) = delete;
    ProtocolConnection& operator=(const ProtocolConnection&) = delete;

    void handle_line(std::string_view line);
    // Disconnects: cancels active searches owned by this connection (cause
    // "shutdown") and waits for them to finish. Safe to call more than once.
    void on_disconnect();
    const std::string& connection_id() const noexcept;

    struct Impl;
    Impl& impl() noexcept { return *impl_; }

private:
    std::unique_ptr<Impl> impl_;
};

}  // namespace five::service
