#include "traits.hpp"

#include <utility>

namespace bazi {

int stem_element(int stem) {
    return stem / 2;
}

int branch_element(int branch) {
    constexpr int elements[] = {4, 2, 0, 0, 2, 1, 1, 2, 3, 3, 2, 4};
    return elements[branch];
}

int ten_god(int day_stem, int stem) {
    const int relation = (stem_element(stem) - stem_element(day_stem) + 5) % 5;
    return 2 * relation + (day_stem + stem) % 2;
}

std::array<int, 3> hidden_stems(int branch, int order) {
    constexpr std::array<int, 3> hidden[] = {
        {9, -1, -1}, {5, 9, 7}, {0, 2, 4}, {1, -1, -1},
        {4, 1, 9}, {2, 6, 4}, {3, 5, -1}, {5, 3, 1},
        {6, 8, 4}, {7, -1, -1}, {4, 7, 3}, {8, 0, -1},
    };
    auto result = hidden[branch];
    if (order == 2 && (branch == 5 || branch == 8)) std::swap(result[1], result[2]);
    return result;
}

int sexagenary(BaziPillar pillar) {
    // Each successive ten-day group starts two branches earlier.
    const int group = (pillar.stem - pillar.branch + 12) % 12 / 2;
    return 10 * group + pillar.stem;
}

int growth_stage(int stem, int branch, int rule) {
    constexpr int start[] = {11, 6, 2, 9, 2, 9, 5, 0, 8, 3};
    if (rule == 2 && (stem == 4 || stem == 5)) stem += 4;
    const int distance = branch - start[stem];
    return (12 + (stem % 2 == 0 ? distance : -distance)) % 12;
}

std::array<int, 2> void_branches(BaziPillar pillar) {
    const int first = 10 - 2 * (sexagenary(pillar) / 10);
    return {first, first + 1};
}

Palaces palaces(const Natal& natal) {
    const auto& [year, month, day, hour] = natal;
    // Offsets from Yin (Tiger), with the first stem determined by the year.
    const auto palace = [year_stem = year.stem](int offset) -> BaziPillar {
        return {(year_stem * 2 + 2 + offset) % 10, (2 + offset) % 12};
    };
    const int m = (month.branch + 10) % 12;
    const int h = (hour.branch + 10) % 12;
    return {
        {(month.stem + 1) % 10, (month.branch + 3) % 12},
        {(day.stem + 5) % 10, (13 - day.branch) % 12},
        palace((23 - m - h) % 12),
        palace((m + hour.branch + 1) % 12),
    };
}

}  // namespace bazi
