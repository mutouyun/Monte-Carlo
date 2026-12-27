#pragma once

#include <chrono>
#include <optional>

namespace five::search {

// Injectable monotonic clock (defaults to steady_clock when deps.clock == null).
class IClock {
public:
    using TimePoint = std::chrono::steady_clock::time_point;
    virtual ~IClock() = default;
    virtual TimePoint now() const noexcept = 0;
};

class SystemClock final : public IClock {
public:
    TimePoint now() const noexcept override { return std::chrono::steady_clock::now(); }
};

// Cancellation / hard deadline. Implementations must be safe to call from the
// searching thread while the service thread requests cancellation.
// Progress is a separate IProgressSink (see search_result.hpp).
class JobContext {
public:
    virtual ~JobContext() = default;
    virtual bool cancelled() const noexcept = 0;
    virtual std::optional<IClock::TimePoint> deadline() const noexcept = 0;
};

class NullJobContext final : public JobContext {
public:
    bool cancelled() const noexcept override { return false; }
    std::optional<IClock::TimePoint> deadline() const noexcept override { return std::nullopt; }
};

}  // namespace five::search
