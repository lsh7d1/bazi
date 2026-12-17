#include "diagnostics.hpp"
#include "civil.hpp"

#include <algorithm>
#include <utility>

namespace bazi {
namespace {

constexpr int64_t minute_us = 60 * second_us;
// Allow for UTC steps and historical drift; filter by the actual TT distance below.
constexpr int64_t radius = minute_us + 2 * second_us;

enum Kind { year = 1, month, zhongqi, day, hour, lunar_month, dst };

BaziTime nearby_jump(const Zones& zones, int region, const BaziInstantV1& birth) {
    const auto& time = birth.time;
    if (time.flags & BAZI_FIXED) return {};
    // A nearby transition puts one of these wall labels in its gap or fold.
    // The selected instant, not just the repeated label, determines proximity.
    const auto wall = time.unix_sec[time.selected] + time.offset_sec[time.selected];
    for (auto delta : {-radius, radius}) {
        BaziTime probe{};
        const auto status = zones.resolve(region, false, BAZI_EARLIER, wall + delta / second_us, &probe);
        if (status == BAZI_GAP || probe.count == 2) return probe;
    }
    return {};
}

} // namespace

std::vector<Boundary> boundaries(const BaziEngine& engine, const BaziRequestV1& req,
                                 const BaziChartV1& chart, BaziCivil* last_clock) {
    const auto& sky = engine.sky;
    const auto& birth = chart.instant;
    const auto start = birth.unix_us;
    const auto end = start + (req.precision == BAZI_WHOLE_MINUTE ? minute_us - 1 : 0);
    const auto last_tt = sky.scale.to_tt(end);
    std::vector<Boundary> result;
    const auto add = [&](int type, int64_t u, int term = -1, int64_t event_tt = 0) {
        const auto tt = term < 0 ? sky.scale.to_tt(u) : event_tt;
        const auto distance = tt - birth.tt_us;
        const bool crosses = term < 0 ? start < u && u <= end : distance > 0 && tt <= last_tt;
        if (crosses || (distance >= -minute_us && distance <= minute_us))
            result.push_back({type, tt, u, distance, crosses, term});
    };

    const auto& terms = sky.terms;
    const auto it = std::lower_bound(terms.begin(), terms.end(), birth.tt_us - minute_us);
    if (it != terms.end() && *it <= std::max(birth.tt_us + minute_us, last_tt)) {
        const int term = static_cast<int>((it - terms.begin()) % 24);
        const auto u = sky.scale.to_unix(*it);
        if (term == 2) add(year, u, term, *it);
        add(term % 2 ? zhongqi : month, u, term, *it);
    }

    const auto lo = start - radius, hi = start + radius;
    const auto date = day_number(hi + beijing_us);
    const auto midnight = date * day_us - beijing_us;
    BaziLunar lunar{};
    if (midnight >= lo && sky.lunar.from_day(date, &lunar) && lunar.day == 1)
        add(lunar_month, midnight);

    const auto jump = nearby_jump(*engine.zones, req.region, birth);
    const auto transition = jump.transition_sec * second_us;
    const bool changes = jump.offset_sec[0] != jump.offset_sec[1];
    if (changes && jump.is_dst[0] != jump.is_dst[1]) add(dst, transition);

    // Compare the effective day and the two-hour period including its date.
    // This also handles a civil jump which skips a boundary or repeats an hour.
    const auto clock_at_instant = [&](int64_t u) {
        BaziCivil clock;
        if (req.clock == BAZI_CIVIL) {
            const auto& time = birth.time;
            const int offset = changes ? jump.offset_sec[u >= transition] : time.offset_sec[time.selected];
            clock = clock_at(u + offset * second_us);
        } else {
            BaziSolarV1 solar{};
            sky.solar(u, req.longitude_deg, solar);
            clock = req.clock == BAZI_MEAN_SOLAR ? solar.mean : solar.apparent;
        }
        return clock;
    };
    if (last_clock) *last_clock = clock_at_instant(end);
    const auto periods = [&](int64_t u) {
        const auto clock = clock_at_instant(u);
        const auto d = record_date(clock) - epoch_day;
        return std::make_pair(pillar_dates(clock, req.rollover).day, d * 12 + (clock.hour + 1) / 2);
    };
    const auto report = [&](int64_t u, auto before, auto after) {
        if (before.first != after.first) add(day, u);
        if (before.second != after.second) add(hour, u);
    };
    // Each continuous piece spans less than three minutes. Invert the chart's
    // own rounded solar clock to the first microsecond of the new period.
    const auto search = [&](int64_t left, int64_t right) {
        const auto before = periods(left), after = periods(right);
        if (before == after) return;
        while (right - left > 1) {
            const auto mid = left + (right - left) / 2;
            if (periods(mid) == before) left = mid;
            else right = mid;
        }
        report(right, before, after);
    };
    // UTC scale adjustments affecting the equation of time occur at UTC midnight.
    const auto split = req.clock == BAZI_CIVIL && changes ? transition : day_number(hi) * day_us;
    if (lo <= split && split <= hi) {
        search(lo - 1, split - 1);
        report(split, periods(split - 1), periods(split));
        search(split, hi);
    } else {
        search(lo - 1, hi);
    }
    std::sort(result.begin(), result.end(), [](const Boundary& a, const Boundary& b) {
        return a.tt_us == b.tt_us ? a.type < b.type : a.tt_us < b.tt_us;
    });
    return result;
}

} // namespace bazi
