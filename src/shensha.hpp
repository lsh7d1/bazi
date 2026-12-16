#pragma once

#include "entities.hpp"
#include <vector>

namespace bazi {
struct Hit {
    uint32_t id, rule;
    Ref target;
    std::vector<Ref> evidence;
};

std::vector<Hit> shensha(const Natal&, int sex, const Moving* moving = nullptr);
}  // namespace bazi
