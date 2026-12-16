#pragma once

#include "chart.hpp"
#include "luck.hpp"
#include "relations.hpp"
#include "shensha.hpp"
#include "traits.hpp"

namespace bazi {
struct Rules {
    int rollover = 1, order = 1, growth = 1, direction = 1, conversion = 1, shen_sha = 1;
};

struct Reading {
    Rules rules;
    int sex = 0;
    BaziRequestV1 request{};
    BaziChartV1 chart{};
    Natal natal{};
    LuckStart start{};
};

struct LuckItem {
    Period span;
    uint32_t id;
    std::vector<Relation> links;
    std::vector<Hit> hits;
};

struct Expansion {
    std::vector<LuckItem> nodes, context;
};

bool expand(const Astronomy&, const Reading&, int slot, int first, int last, int month, Expansion&);
} // namespace bazi
