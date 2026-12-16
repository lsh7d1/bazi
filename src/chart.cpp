#include "chart.hpp"
#include "civil.hpp"

#include <algorithm>
#include <cmath>

using namespace bazi;

namespace {
constexpr int64_t minute_us = 60 * second_us;
constexpr int64_t hour_us = 60 * minute_us;

BaziPillar pillar(int64_t index) {
    return {static_cast<int32_t>(mod(index, 10)), static_cast<int32_t>(mod(index, 12))};
}

void year_month(const Astronomy& sky, const BaziRequestV1& input, BaziChartV1& chart) {
    const auto tt = chart.instant.tt_us;
    const auto& terms = sky.terms;
    // The even entries starting at Xiaohan are jie. Equality belongs to the new month.
    const auto past = std::upper_bound(terms.begin(), terms.end(), tt) - terms.begin();
    const int index = (static_cast<int>(past) - 1) & ~1;
    chart.previous_jie = sky.event(terms[index], index % 24);
    chart.next_jie = sky.event(terms[index+2], (index+2) % 24);
    chart.since_jie_us = tt - chart.previous_jie.tt_us;
    chart.until_jie_us = chart.next_jie.tt_us - tt;
    if (std::min(chart.since_jie_us, chart.until_jie_us) <= minute_us) chart.flags |= BAZI_NEAR_TERM;
    if (input.precision == BAZI_WHOLE_MINUTE &&
        chart.next_jie.tt_us < sky.scale.to_tt(chart.instant.unix_us + minute_us - 1) + 1) {
        chart.flags |= BAZI_CROSSES_TERM;
    }

    // Lichun (index 2) starts both the year and the Yin month.
    const int year = Astronomy::first_year + (index - 2) / 24;
    const int month = ((index - 2) % 24) / 2;
    chart.year = pillar(year - 1984);
    chart.month = {(2 * (chart.year.stem % 5) + 2 + month) % 10, (month + 2) % 12};
}

void day_hour(int rollover, BaziChartV1& chart) {
    const auto& c = chart.chart_clock;
    const auto days = cctz::civil_day(c.year, c.month, c.day) - epoch_day;
    const auto day_index = days + 2440588 + 49;
    const int late_zi = c.hour == 23;
    chart.day = pillar(day_index + (rollover == BAZI_ZI_START && late_zi));
    const int branch = (c.hour + 1) / 2 % 12;
    const int hour_base = pillar(day_index + late_zi).stem;
    chart.hour = {(hour_base * 2 + branch) % 10, branch};

    const auto us = c.hour * hour_us + c.minute * minute_us + c.second * second_us + c.microsecond;
    const auto near = [](int64_t value, int64_t period) {
        const auto r = value % period;
        return std::min(r, period - r) <= minute_us;
    };
    if (near(us + (rollover == BAZI_ZI_START ? hour_us : 0), day_us)) chart.flags |= BAZI_NEAR_DAY;
    if (near(us + hour_us, 2 * hour_us)) chart.flags |= BAZI_NEAR_HOUR;
}
} // namespace

BaziStatus BaziEngine::resolve(const BaziRequestV1& req, BaziInstantV1& result) const {
    auto& time = result.time;
    time.selected = -1;
    const auto& c = req.civil;
    if (c.year < 1900 || c.year > 2100) return BAZI_RANGE;
    if (req.reserved || req.policy < BAZI_AUTO || req.policy > BAZI_FIXED_UTC8 ||
        req.precision < BAZI_EXACT || req.precision > BAZI_WHOLE_MINUTE ||
        (req.precision == BAZI_WHOLE_MINUTE && (c.second || c.microsecond)) ||
        !valid_date(c.year, c.month, c.day) || c.hour < 0 || c.hour > 23 ||
        c.minute < 0 || c.minute > 59 || c.second < 0 || c.second > 59 ||
        c.microsecond < 0 || c.microsecond >= second_us) return BAZI_INVALID;
    const auto wall = cctz::civil_second(c.year, c.month, c.day, c.hour, c.minute, c.second);
    const auto status = zones->resolve(req.region, req.policy == BAZI_FIXED_UTC8, req.fold,
                                       wall - epoch_sec, &time);
    result.flags = time.flags;
    if (c.year < 1949) result.flags |= BAZI_HISTORICAL_APPROX;
    if (status != BAZI_OK) return status;
    result.unix_us = time.unix_sec[time.selected] * second_us + c.microsecond;
    result.tt_us = sky.scale.to_tt(result.unix_us);
    result.flags |= sky.flags(result.unix_us);
    return BAZI_OK;
}

BaziStatus BaziEngine::compute(const BaziRequestV1& req, BaziChartV1& chart) const {
    auto& instant = chart.instant;
    instant.struct_size = sizeof(instant);
    const auto status = resolve(req, instant);
    chart.flags = instant.flags;
    if (status != BAZI_OK) return status;
    if (req.clock < BAZI_CIVIL || req.clock > BAZI_APPARENT_SOLAR ||
        req.rollover < BAZI_MIDNIGHT || req.rollover > BAZI_ZI_START ||
        req.has_longitude > 1 || (!req.has_longitude && req.clock != BAZI_CIVIL)) return BAZI_INVALID;

    chart.chart_clock = req.civil;
    if (req.has_longitude) {
        if (!std::isfinite(req.longitude_deg) || std::abs(req.longitude_deg) > 180) return BAZI_INVALID;
        chart.solar.struct_size = sizeof(chart.solar);
        if (!sky.solar(instant.unix_us, req.longitude_deg, chart.solar)) return BAZI_RANGE;
        if (req.clock == BAZI_MEAN_SOLAR) chart.chart_clock = chart.solar.mean;
        if (req.clock == BAZI_APPARENT_SOLAR) chart.chart_clock = chart.solar.apparent;
    }
    if (!sky.lunar.from_day(day_number(instant.unix_us + beijing_us), &chart.lunar)) return BAZI_RANGE;
    year_month(sky, req, chart);
    day_hour(req.rollover, chart);
    return BAZI_OK;
}
