#pragma once

#include <cstdint>

namespace c4 {

// Fixed 32 Hz source-frame schedule. Pure arithmetic over caller-supplied
// monotonic nanoseconds: windowed runs feed the wall clock and catch up every
// due tick; headless runs advance one tick at a time with no clock at all.
// Each tick's deadline is epoch + n * interval, so the seconds published to
// GameSession::update are n / 32 exactly in both modes.
class SourceClock {
public:
    static constexpr std::uint64_t interval_ns = 1'000'000'000ULL / 32;

    constexpr explicit SourceClock(std::uint64_t epoch_ns) noexcept
        : epoch_(epoch_ns), next_(epoch_ns) {}

    // Ticks whose deadline is at or before now (catch-up count, never negative).
    constexpr std::uint64_t ticks_due(std::uint64_t now_ns) const noexcept {
        return now_ns < next_ ? 0 : (now_ns - next_) / interval_ns + 1;
    }
    constexpr bool due(std::uint64_t now_ns) const noexcept { return next_ <= now_ns; }
    // Deadline of the next tick to run.
    constexpr std::uint64_t next_tick_ns() const noexcept { return next_; }
    // Seconds from the epoch to the next tick's deadline.
    constexpr double next_tick_seconds() const noexcept {
        return static_cast<double>(next_ - epoch_) / 1'000'000'000.0;
    }
    constexpr void advance() noexcept { next_ += interval_ns; }

private:
    std::uint64_t epoch_;
    std::uint64_t next_;
};

} // namespace c4
