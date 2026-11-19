#include "../../pvzPerf/Lawn/PlantLaunchClock.h"
#include <cassert>
#include <cstdio>

int main()
{
    constexpr auto tick = PlantLaunchClock::Tick;
    int draws = 0;
    auto roll = [&](int value) {
        return PlantLaunchClock::RollInterval(300 * tick, 1650 * tick, [&] {
            ++draws;
            return value;
        });
    };
    assert(roll(0) == 300 * tick);
    assert(roll(1350) == 1650 * tick);
    assert(roll(1351) == 300 * tick);
    assert(draws == 3);
    assert(!PlantLaunchClock::Crossed(100, 110, 100));
    assert(PlantLaunchClock::Crossed(100, 110, 110));
    assert(PlantLaunchClock::Add(100, 23) == 123);
    bool overflow = false;
    try { (void)PlantLaunchClock::Add(INT64_MAX, 1); }
    catch (const std::overflow_error&) { overflow = true; }
    assert(overflow);
    std::puts("plant launch single-draw tick intervals, crossing and overflow passed");
}
