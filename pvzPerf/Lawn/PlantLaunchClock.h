#pragma once
#include <cstdint>
#include <limits>
#include <stdexcept>

namespace PlantLaunchClock
{
constexpr std::int64_t Tick = 10'000'000;
constexpr int MaxEventsPerUpdate = 4096;

inline std::int64_t Add(std::int64_t time, std::int64_t duration)
{
    if (duration < 0 || time > INT64_MAX - duration)
        throw std::overflow_error("plant launch deadline overflow");
    return time + duration;
}

// Sample one legacy tick offset. Deadlines remain in nanoseconds.
template<class Draw31>
std::int64_t RollInterval(std::int64_t low, std::int64_t high, Draw31 draw)
{
    if (low < 0 || high < low)
        throw std::overflow_error("invalid plant launch interval");
    const auto choices = (high - low) / Tick + 1;
    return low + (static_cast<std::int64_t>(draw()) % choices) * Tick;
}

inline bool Crossed(std::int64_t start, std::int64_t end, std::int64_t event)
{
    return start < event && event <= end;
}
}
