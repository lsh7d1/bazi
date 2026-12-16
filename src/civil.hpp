#pragma once

#include "bazi.h"
#include "cctz/civil_time.h"

#include <cstdint>

namespace bazi {

constexpr int64_t second_us = 1'000'000;
constexpr int64_t day_us = 86'400 * second_us;
constexpr int64_t beijing_us = 28'800 * second_us;
constexpr cctz::civil_day epoch_day{1970, 1, 1};
constexpr cctz::civil_second epoch_sec{1970, 1, 1};

inline constexpr int64_t mod(int64_t value, int64_t divisor) {
    const auto r = value % divisor;
    return r < 0 ? r + divisor : r;
}

inline int32_t day_number(int64_t wall_us) {
    return static_cast<int32_t>((wall_us - mod(wall_us, day_us)) / day_us);
}

inline BaziCivil clock_at(int64_t wall_us) {
    const auto fraction = mod(wall_us, second_us);
    const auto c = epoch_sec + (wall_us - fraction) / second_us;
    return {static_cast<int32_t>(c.year()), c.month(), c.day(), c.hour(),
            c.minute(), c.second(), static_cast<int32_t>(fraction)};
}

inline bool valid_date(int year, int month, int day) {
    return month >= 1 && month <= 12 && day >= 1 && day <= 31 &&
           cctz::civil_day(year, month, day).day() == day;
}

} // namespace bazi
