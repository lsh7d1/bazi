#include "luck.hpp"
#include "civil.hpp"

#include <algorithm>

namespace bazi {
namespace {

constexpr int last_year = 2220;
constexpr int lichun(int year) { return (year - Astronomy::first_year) * 24 + 2; }

bool covered(const Astronomy& sky, int64_t birth) {
    return sky.scale.confirmed_until_unix_sec() != 0 &&
           sky.terms.size() > lichun(last_year + 1) &&
           birth >= sky.terms[lichun(1899)] && birth < sky.terms[lichun(2101)];
}

// Shift from the original date, clamping once in the target month.
int64_t add_months(int64_t wall, int months) {
    const auto day = epoch_day + day_number(wall);
    const auto target = cctz::civil_month(day) + months;
    const auto last = cctz::civil_day(target + 1) - 1;
    const auto date = cctz::civil_day(target) + (std::min(day.day(), last.day()) - 1);
    return wall + (date - day) * day_us;
}

BaziPillar shift(BaziPillar base, int steps) {
    return {static_cast<int>(mod(base.stem + int64_t{steps}, 10)),
            static_cast<int>(mod(base.branch + int64_t{steps}, 12))};
}

} // namespace

bool luck_start(const Astronomy& sky, const BaziChartV1& chart, int sex, int direction,
                int conversion, LuckStart& out) {
    const auto birth = chart.instant.tt_us;
    if (!covered(sky, birth) || sex < 0 || sex > 2 || direction < 1 || direction > 3 ||
        (direction == 1 && !sex) || (conversion != 1 && conversion != 2)) return false;

    const bool forward = direction == 1 ? (chart.year.stem % 2 == 0) == (sex == 1)
                                        : direction == 2;
    const auto jie = forward ? chart.next_jie.tt_us : chart.previous_jie.tt_us;
    if (jie < birth - 32 * day_us || jie > birth + 32 * day_us) return false;
    const auto gap = forward ? jie - birth : birth - jie;
    if (gap < 0) return false;

    const auto& scale = sky.scale;
    const auto wall = scale.to_unix(birth) + beijing_us;
    int months;
    int64_t rest, start;
    if (conversion == 1) {
        const auto age = gap * 120;
        months = static_cast<int>(age / (30 * day_us));
        rest = age % (30 * day_us);
        start = gap ? scale.to_tt(add_months(wall, months) + rest - beijing_us) : birth;
    } else {
        // 365.2422 / 3 = 608737 / 5000. Round only once, to the nearest TT microsecond.
        start = birth + (gap * 608737 + 2500) / 5000;
        const auto target = scale.to_unix(start) + beijing_us;
        const auto first = cctz::civil_month(epoch_day + day_number(wall));
        const auto last = cctz::civil_month(epoch_day + day_number(target));
        months = static_cast<int>(last - first);
        if (add_months(wall, months) > target) --months;
        rest = target - add_months(wall, months);
    }
    if (start < birth) return false;
    const auto seconds = static_cast<int>(rest / second_us);
    out = {forward ? 1 : 2, months / 12, months % 12, seconds / 86400,
           seconds / 3600 % 24, seconds / 60 % 60, seconds % 60, start};
    return true;
}

bool period(const Astronomy& sky, const BaziChartV1& chart, const LuckStart& start,
            int slot, int number, int month, Period& out) {
    const auto birth = chart.instant.tt_us;
    if (!covered(sky, birth) || slot < 5 || slot > 8 || number < 1 ||
        (slot == 8 ? month < 1 || month > 12 : month != 0)) return false;
    if (slot <= 6 && start.direction != 1 && start.direction != 2) return false;
    const int sign = start.direction == 1 ? 1 : -1;
    const auto& terms = sky.terms;
    if (slot == 5) {
        if (start.tt_us < birth || start.tt_us >= terms[lichun(last_year + 1)]) return false;
        const auto wall = sky.scale.to_unix(start.tt_us) + beijing_us;
        // A step starting within the supported years retains its full ten-year interval.
        if (number - 1 > (last_year + 1 - clock_at(wall).year) / 10) return false;
        const auto boundary = [&](int n) {
            return n ? sky.scale.to_tt(add_months(wall, n * 120) - beijing_us) : start.tt_us;
        };
        const auto begin = boundary(number - 1);
        if (begin >= terms[lichun(last_year + 1)]) return false;
        out = {shift(chart.month, sign * number), slot, number, 0, 0, begin, boundary(number)};
        return true;
    }

    const auto past = std::upper_bound(terms.begin(), terms.end(), birth) - terms.begin();
    const int natal = Astronomy::first_year + (static_cast<int>(past) - 3) / 24;
    if (slot == 6) {
        if (number > last_year - natal + 1) return false;
        const int year = natal + number - 1;
        out = {shift(chart.hour, sign * number), slot, number, year, 0,
               number == 1 ? birth : terms[lichun(year)], terms[lichun(year + 1)]};
        return true;
    }
    if (number < natal || number > last_year) return false;
    const auto year = shift({0, 0}, number - 1984);
    if (slot == 7) {
        out = {year, slot, 0, number, 0, terms[lichun(number)], terms[lichun(number + 1)]};
    } else {
        const int i = lichun(number) + 2 * (month - 1);
        const auto yin = BaziPillar{2 * (year.stem % 5) + 2, 2};
        out = {shift(yin, month - 1), slot, 0, number, month, terms[i], terms[i + 2]};
    }
    return true;
}

} // namespace bazi
