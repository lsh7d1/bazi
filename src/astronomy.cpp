#include "astronomy.hpp"
#include "civil.hpp"

#include <cmath>
#include <cstring>

namespace bazi {
namespace {

// The server target is little-endian x86-64. Pack sections may be unaligned.
template<class T> T read(const uint8_t* p) {
    T value;
    std::memcpy(&value, p, sizeof value);
    return value;
}

constexpr int64_t unix_at(int year) {
    return (cctz::civil_second(year, 1, 1) - epoch_sec) * second_us;
}

} // namespace

bool Astronomy::load(const uint8_t* p, size_t size) {
    constexpr size_t header = 64;
    constexpr size_t term_count = 24 * (last_year - first_year + 1);
    if (!p || size < header || std::memcmp(p, "BAZIASTR", 8) != 0 ||
        read<uint32_t>(p+8) != 1 || read<uint32_t>(p+12) != 1 ||
        read<int32_t>(p+16) != first_year || read<int32_t>(p+20) != last_year ||
        read<uint32_t>(p+24) != term_count || read<int64_t>(p+32) != eot_start ||
        read<int64_t>(p+40) != day_us || read<uint32_t>(p+48) != eot_count ||
        read<uint64_t>(p+56) != size) return false;

    const size_t moon_count = read<uint32_t>(p+28);
    const size_t scale_size = read<uint32_t>(p+52);
    if (moon_count < 4000 || moon_count > 4100 ||
        size != header + (term_count + moon_count) * 8 + eot_count * 2 + scale_size ||
        !scale.load(p + size - scale_size, scale_size)) return false;

    scale_revision = read<uint32_t>(p + size - scale_size + 28);
    p += header;
    const auto decode = [&](auto& dest, size_t n) {
        dest.resize(n);
        const size_t bytes = sizeof(dest[0]) * n;
        std::memcpy(dest.data(), p, bytes);
        p += bytes;
    };
    decode(terms, term_count);
    decode(moons, moon_count);
    decode(eot_, eot_count);
    for (size_t i = 0; i < eot_count; ++i) {
        if (std::abs(eot_[i]) > 11000 || (i && std::abs(eot_[i] - eot_[i-1]) > 400)) return false;
    }

    const auto calendar_days = [&](const std::vector<int64_t>& events, bool solar,
                                   std::vector<int32_t>& days) {
        const auto min_gap = (solar ? 14 : 29) * day_us;
        const auto max_gap = (solar ? 16 : 30) * day_us;
        const auto begin = unix_at(first_year) - unix_at(2000) - day_us / 2;
        const auto end = unix_at(last_year + 1) - unix_at(2000) - day_us / 2;
        days.reserve(events.size());
        for (size_t i = 0; i < events.size(); ++i) {
            const auto t = events[i];
            if (t < begin || t >= end || (i && (t - events[i-1] < min_gap ||
                                                t - events[i-1] > max_gap))) return false;
            const int32_t d = day_number(scale.to_unix(t) + beijing_us);
            if (solar) {
                const auto date = epoch_day + d;
                if (date.year() != first_year + static_cast<int>(i / 24) ||
                    date.month() != 1 + static_cast<int>((i % 24) / 2) ||
                    (i % 2 == 0 ? date.day() > 10 : date.day() < 15)) return false;
            }
            days.push_back(d);
        }
        return events.front() - begin < max_gap && end - events.back() < max_gap;
    };
    std::vector<int32_t> term_days, moon_days;
    return calendar_days(terms, true, term_days) && calendar_days(moons, false, moon_days) &&
           lunar.build(term_days, moon_days);
}

uint32_t Astronomy::flags(int64_t unix_us) const {
    if (unix_us < unix_at(1972)) return BAZI_HISTORICAL_SCALE;
    return scale.predicted(unix_us) ? BAZI_PREDICTED : 0;
}

BaziEvent Astronomy::event(int64_t tt_us, int term) const {
    const auto u = scale.to_unix(tt_us);
    return {tt_us, u, term, flags(u)};
}

bool Astronomy::solar(int64_t unix_us, double longitude, BaziSolarV1& out) const {
    if (unix_us < unix_at(1900) - day_us || unix_us >= unix_at(2101) + day_us) return false;
    const auto delta = scale.to_tt(unix_us) - eot_start;
    if (delta < 0 || delta >= static_cast<int64_t>(eot_count - 1) * day_us) return false;
    const auto i = static_cast<size_t>(delta / day_us);
    const double fraction = static_cast<double>(delta % day_us) / day_us;
    out.flags = flags(unix_us);
    out.eot_sec = (eot_[i] + (eot_[i+1] - eot_[i]) * fraction) / 10.0;
    out.longitude_sec = longitude * 240.0;
    out.mean = clock_at(unix_us + std::llround(out.longitude_sec * second_us));
    out.apparent = clock_at(unix_us + std::llround((out.longitude_sec + out.eot_sec) * second_us));
    return true;
}

} // namespace bazi
