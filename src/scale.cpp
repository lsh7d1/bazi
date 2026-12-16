#include "scale.hpp"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <utility>

namespace bazi {
namespace {

constexpr int64_t day = 86'400'000'000;
constexpr int64_t week = 7 * day;
constexpr int64_t first = -26662 * day;       // 1897-01-01
constexpr int64_t utc_start = -3653 * day;    // 1960-01-01
constexpr int64_t leaps_start = 730 * day;   // 1972-01-01
constexpr int64_t j2000 = 946'728'000'000'000;
constexpr size_t samples = (utc_start - first) / week + 1;
constexpr uint32_t hold_last_tai_utc = 1;

// BZSCALE1 fields are little-endian; x86-64 permits unaligned input via memcpy.
template<typename T>
T field(const uint8_t* p) {
    T value;
    std::memcpy(&value, p, sizeof(value));
    return value;
}

uint32_t checksum(const uint8_t* data, size_t size) {
    uint32_t crc = 0xffffffffu;
    for (size_t i = 0; i < size; ++i) {
        if (i >= 28 && i < 32) continue;
        crc ^= data[i];
        for (int bit = 0; bit < 8; ++bit)
            crc = (crc >> 1) ^ ((crc & 1u) ? 0xedb88320u : 0u);
    }
    return ~crc;
}

}  // namespace

int64_t Scale::Segment::offset_us(int64_t unix_us) const {
    if (!rate_ns_per_day) return offset_ns / 1000;
    // The three ERFA rates are exactly 13, 15 or 30 ns per second.
    const int64_t drift = (unix_us - start_us) * (rate_ns_per_day / 86400);
    return (offset_ns * 1'000'000 + drift + 500'000'000) / 1'000'000'000;
}

bool Scale::load(const uint8_t* data, size_t size) {
    if (!data || size < 32 || std::memcmp(data, "BZSCALE1", 8) ||
        field<uint32_t>(data + 8) != hold_last_tai_utc) return false;
    const size_t count = field<uint32_t>(data + 12);
    const int64_t until = field<int64_t>(data + 16);
    if (count < 42 || count > 256 || field<uint32_t>(data + 24) != samples ||
        size != 32 + count * 24 + samples * 4 || until % day != 0 ||
        until < 1'798'761'600'000'000 || until > 8'078'572'800'000'000 ||
        field<uint32_t>(data + 28) != checksum(data, size)) return false;

    std::vector<Segment> segments;
    segments.reserve(count);
    const uint8_t* p = data + 32;
    for (size_t i = 0; i < count; ++i, p += 24) {
        const Segment s{field<int64_t>(p), field<int64_t>(p + 8), field<int64_t>(p + 16)};
        if (s.start_us < utc_start || s.start_us >= until || s.start_us % day ||
            s.offset_ns < 32'184'000'000 || s.offset_ns > 300'000'000'000 ||
            (i && s.start_us <= segments.back().start_us)) return false;
        if (i < 14) {
            if (s.start_us >= leaps_start || (s.rate_ns_per_day != 1'123'200 &&
                s.rate_ns_per_day != 1'296'000 && s.rate_ns_per_day != 2'592'000)) return false;
            if (!i && (s.start_us != utc_start || s.offset_ns != 33'127'482'000)) return false;
        } else {
            if (s.rate_ns_per_day != 0) return false;
            if (i == 14) {
                if (s.start_us != leaps_start || s.offset_ns != 42'184'000'000) return false;
            } else if (std::abs(s.offset_ns - segments.back().offset_ns) != 1'000'000'000 ||
                       s.start_us - segments.back().start_us < 180 * day) return false;
            if (i == 41 && (s.start_us != 1'483'228'800'000'000 ||
                            s.offset_ns != 69'184'000'000)) return false;
        }
        if (i && i <= 14 && std::abs(segments.back().offset_us(s.start_us) -
                                     s.offset_us(s.start_us)) > 110'000) return false;
        segments.push_back(s);
    }

    std::vector<int32_t> history(samples);
    std::memcpy(history.data(), p, samples * 4);
    for (size_t i = 0; i < samples; ++i) {
        if (history[i] < -10'000'000 || history[i] > 40'000'000 ||
            (i && std::abs(history[i] - history[i - 1]) > 50'000)) return false;
    }
    if (std::abs(history.back() - segments.front().offset_us(utc_start)) > 100'000)
        return false;
    segments_ = std::move(segments);
    delta_t_us_ = std::move(history);
    confirmed_before_ = until;
    return true;
}

int64_t Scale::historical_us(int64_t unix_us) const {
    if (unix_us <= first) return delta_t_us_.front();
    if (unix_us >= utc_start) return delta_t_us_.back();
    const int64_t elapsed = unix_us - first;
    const size_t i = static_cast<size_t>(elapsed / week);
    const int64_t change = (delta_t_us_[i + 1] - delta_t_us_[i]) * (elapsed % week);
    return delta_t_us_[i] + (change + (change < 0 ? -week / 2 : week / 2)) / week;
}

int64_t Scale::to_tt(int64_t unix_us) const {
    if (unix_us < utc_start) return unix_us - j2000 + historical_us(unix_us);
    const auto next = std::upper_bound(segments_.begin(), segments_.end(), unix_us,
        [](int64_t t, const Segment& s) { return t < s.start_us; });
    return unix_us - j2000 + (next - 1)->offset_us(unix_us);
}

int64_t Scale::to_unix(int64_t tt_us) const {
    const int64_t t = tt_us + j2000;
    // Search on the TT axis so a backward UTC adjustment selects the newer segment.
    const auto next = std::upper_bound(segments_.begin(), segments_.end(), t,
        [](int64_t value, const Segment& s) { return value < s.start_us + s.offset_us(s.start_us); });
    int64_t u;
    if (next == segments_.begin()) {
        u = t - historical_us(t);
        u = t - historical_us(u);
    } else {
        const Segment& s = *(next - 1);
        u = t - s.offset_us(t);
        if (s.rate_ns_per_day) u = t - s.offset_us(u);
    }
    // POSIX has no 23:59:60. Collapse a forward gap to the last preceding microsecond.
    return next == segments_.end() ? u : std::min(u, next->start_us - 1);
}

}  // namespace bazi
