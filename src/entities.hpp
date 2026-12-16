#pragma once

#include "bazi.h"
#include <array>
#include <cstdint>

namespace bazi {
using Natal = std::array<BaziPillar, 4>;

struct Ref {
    int slot, part;
    int hidden = -1;
    uint32_t node = 0;
};

struct Moving {
    BaziPillar pillar;
    int slot;
    uint32_t node;
};
}  // namespace bazi
