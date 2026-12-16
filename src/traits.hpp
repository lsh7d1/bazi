#pragma once

#include "entities.hpp"

namespace bazi {

// Inputs are valid zero-based stems, branches and sexagenary pillars.
int stem_element(int stem);
int branch_element(int branch);
int ten_god(int day_stem, int stem);
std::array<int, 3> hidden_stems(int branch, int order = 1);
int sexagenary(BaziPillar pillar);
int growth_stage(int stem, int branch, int rule = 1);
std::array<int, 2> void_branches(BaziPillar pillar);

struct Palaces {
    BaziPillar origin, breath, life, body;
};
Palaces palaces(const Natal& natal);

}  // namespace bazi
