#pragma once

#include "chart.hpp"

#include <cstdint>
#include <vector>

namespace bazi {

struct Boundary {
    int type;
    int64_t tt_us, unix_us, distance_us;
    bool crosses;
    int term;
};

// Requires a successful chart computed from the same request.
std::vector<Boundary> boundaries(const BaziEngine&, const BaziRequestV1&, const BaziChartV1&,
                                 BaziCivil* last_clock = nullptr);

} // namespace bazi
