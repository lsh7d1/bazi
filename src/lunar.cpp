#include "lunar.hpp"

#include <algorithm>
#include <cstddef>
#include <tuple>

namespace bazi {

bool Lunar::build(const std::vector<int32_t>& terms, const std::vector<int32_t>& moons) {
    constexpr int32_t first_year = 1898;
    constexpr std::size_t per_year = 24;
    if (terms.size() < 2 * per_year || terms.size() % per_year != 0 || moons.empty()) {
        return false;
    }
    for (std::size_t i = 1; i < terms.size(); ++i) {
        if (terms[i] <= terms[i - 1]) return false;
    }
    for (std::size_t i = 1; i < moons.size(); ++i) {
        const auto days = static_cast<int64_t>(moons[i]) - moons[i - 1];
        if (days != 29 && days != 30) return false;
    }

    // Both events are Beijing civil dates. A solstice on a new moon starts month 11.
    const auto solstice_month = [&](std::size_t index) {
        return std::upper_bound(moons.begin(), moons.end(), terms[index]) - moons.begin() - 1;
    };
    auto first = solstice_month(per_year - 1);
    if (first < 0) return false;

    std::vector<Month> months;
    months.reserve(moons.size());
    int32_t year = first_year;
    for (std::size_t ws = 2 * per_year - 1; ws < terms.size(); ws += per_year) {
        const auto next = solstice_month(ws);
        const auto count = next - first;
        if (count != 12 && count != 13) return false;

        // Starting at Minor Cold, odd term indices are principal terms (中气).
        // In a 13-month span, the first [start, end) without a principal term is leap.
        auto principal = ws - per_year;
        bool need_leap = count == 13;
        int32_t number = 11;
        for (auto k = first; k < next; ++k) {
            const auto i = static_cast<std::size_t>(k);
            while (principal < ws && terms[principal] < moons[i]) principal += 2;
            const bool leap = need_leap && terms[principal] >= moons[i + 1];
            if (leap) {
                need_leap = false;
            } else if (k != first) {
                number = number % 12 + 1;
                if (number == 1) ++year;
            }
            months.push_back({moons[i], moons[i + 1], year, number, leap});
        }
        if (need_leap) return false;
        first = next;
    }
    months_.swap(months);
    return true;
}

bool Lunar::from_day(int32_t day, BaziLunar* out) const {
    if (!out) return false;
    const auto it = std::upper_bound(months_.begin(), months_.end(), day,
        [](int32_t d, const Month& m) { return d < m.end; });
    if (it == months_.end() || day < it->start) return false;
    *out = {it->year, it->number, day - it->start + 1, it->leap};
    return true;
}

bool Lunar::to_day(const BaziLunar& date, int32_t* out) const {
    if (!out || date.day < 1) return false;
    const auto key = std::tie(date.year, date.month, date.leap);
    const auto it = std::lower_bound(months_.begin(), months_.end(), key,
        [](const Month& m, const auto& value) {
            return std::tie(m.year, m.number, m.leap) < value;
        });
    if (it == months_.end() || std::tie(it->year, it->number, it->leap) != key ||
        date.day > it->end - it->start) return false;
    *out = it->start + (date.day - 1);
    return true;
}

}  // namespace bazi
