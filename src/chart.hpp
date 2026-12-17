#pragma once

#include "astronomy.hpp"
#include "zone.hpp"
#include "civil.hpp"

namespace bazi {

inline cctz::civil_day record_date(const BaziCivil& c) { return cctz::civil_day(c.year, c.month, c.day); }

inline int chart_hour_branch(const BaziCivil& clock) { return (clock.hour + 1) / 2 % 12; }

struct PillarDates {
    cctz::civil_day day, hour_stem;
};

inline PillarDates pillar_dates(const BaziCivil& clock, int rollover) {
    const auto date = record_date(clock);
    // Late Zi advances the hour stem under both rules, but not always the day.
    const bool late = clock.hour == 23;
    return {date + (late && rollover == BAZI_ZI_START), date + late};
}

inline int64_t day_index(cctz::civil_day date) { return (date - epoch_day) + 2440588 + 49; }

} // namespace bazi

struct BaziEngine {
    std::unique_ptr<bazi::Zones> zones;
    bazi::Astronomy sky;

    BaziStatus resolve(const BaziRequestV1& input, BaziInstantV1& result) const;
    BaziStatus compute(const BaziRequestV1& input, BaziChartV1& result) const;
};
