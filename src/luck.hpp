#pragma once

#include "entities.hpp"
#include "astronomy.hpp"

namespace bazi {

struct LuckStart {
    int direction;
    int years, months, days, hours, minutes, seconds;
    int64_t tt_us;
};

struct Period {
    BaziPillar pillar;
    int slot, index, year, month;
    int64_t begin, end;
};

bool luck_start(const Astronomy&, const BaziChartV1&, int sex, int direction,
                int conversion, LuckStart&);
bool period(const Astronomy&, const BaziChartV1&, const LuckStart&, int slot,
            int number, int month, Period&);

} // namespace bazi
