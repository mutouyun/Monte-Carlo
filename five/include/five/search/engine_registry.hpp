#pragma once

#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

#include "five/search/search_engine.hpp"

namespace five::search {

struct EngineRegistration {
    EngineCapabilities capabilities;
    std::string display_name;
    std::string description;
    std::function<std::unique_ptr<ISearchEngine>()> factory;
};

// Explicit engine registry (P2). Registration is explicit (builtin() calls
// register_builtin_engines on first use); callers/tests may register mock
// engines into a local registry and inject it into the service. Lookups are
// mutex-protected; register before serving (or while no search is running).
class EngineRegistry {
public:
    static EngineRegistry& builtin();

    bool register_engine(EngineRegistration registration, std::string* error = nullptr);
    const EngineRegistration* find(std::string_view engine_id, std::string_view version = {}) const;
    bool has_engine(std::string_view engine_id) const;
    std::vector<EngineRegistration> list() const;

private:
    std::vector<std::shared_ptr<EngineRegistration>> engines_;
    mutable std::mutex mutex_;
};

void register_builtin_engines(EngineRegistry& registry);

}  // namespace five::search
