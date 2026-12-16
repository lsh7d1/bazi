#pragma once

#include "entities.hpp"
#include <vector>

namespace bazi {
struct Participant {
    Ref ref;
    int role;  // 1 member, 2 source, 3 target
};

struct Relation {
    uint32_t id, rule;
    std::vector<Participant> participants;
    int element = -1;
};

// With moving pillars, emit only relations involving moving.back().
std::vector<Relation> relations(const Natal& natal, int order, const std::vector<Moving>& moving = {});
}  // namespace bazi
