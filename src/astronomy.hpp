#pragma once

#include "bazi.h"
#include "lunar.hpp"
#include "scale.hpp"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace bazi {

class Astronomy {
public:
    static constexpr int first_year = 1898;
    static constexpr int last_year = 2225;
    static constexpr int64_t eot_start = -3'155'932'800'000'000LL;
    static constexpr size_t eot_count = 73'420;

    bool load(const uint8_t* data, size_t size);
    uint32_t flags(int64_t unix_us) const;
    BaziEvent event(int64_t tt_us, int term) const;
    bool solar(int64_t unix_us, double longitude, BaziSolarV1& out) const;

    uint32_t scale_revision = 0;
    Scale scale;
    Lunar lunar;
    std::vector<int64_t> terms, moons;
private:
    std::vector<int16_t> eot_;
};

} // namespace bazi
