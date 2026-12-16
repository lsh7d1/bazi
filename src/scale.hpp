#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace bazi {

class Scale {
public:
    bool load(const uint8_t* data, size_t size);

    // POSIX microseconds (UT1 before 1960) and TT microseconds from J2000.
    int64_t to_tt(int64_t unix_us) const;
    int64_t to_unix(int64_t tt_us) const;
    bool predicted(int64_t unix_us) const { return unix_us >= confirmed_before_; }
    int64_t confirmed_until_unix_sec() const { return confirmed_before_ / 1000000; }

private:
    struct Segment {
        int64_t start_us, offset_ns, rate_ns_per_day;
        int64_t offset_us(int64_t unix_us) const;
    };

    int64_t historical_us(int64_t unix_us) const;
    int64_t confirmed_before_ = 0;
    std::vector<Segment> segments_;
    std::vector<int32_t> delta_t_us_;
};

}  // namespace bazi
