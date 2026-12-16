#pragma once

#include "bazi.h"

#include <cstdint>
#include <vector>

namespace bazi {

class Lunar {
public:
    bool build(const std::vector<int32_t>& terms, const std::vector<int32_t>& moons);
    bool from_day(int32_t day, BaziLunar* out) const;
    bool to_day(const BaziLunar& date, int32_t* out) const;

private:
    struct Month {
        int32_t start, end;
        int32_t year, number, leap;
    };
    std::vector<Month> months_;
};

}  // namespace bazi
