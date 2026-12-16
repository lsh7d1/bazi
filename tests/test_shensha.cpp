#include "shensha.hpp"

#include <algorithm>
#include <cassert>
#include <set>
#include <string_view>

namespace {
using namespace bazi;
using Hits = std::vector<Hit>;

BaziPillar cycle(int i) { return {i % 10, i % 12}; }
bool has(const Hits& hits, uint32_t rule, int slot, int part = 3) {
    return std::any_of(hits.begin(), hits.end(), [&](const Hit& h) {
        return h.rule == rule && h.target.slot == slot && h.target.part == part;
    });
}

void specific() {
    Natal n{{{0,0}, {2,2}, {0,0}, {1,1}}};
    const auto hits = shensha(n, 0);
    assert(has(hits, 100001, 4) && has(hits, 100101, 4));
    assert(has(hits, 100012, 3) && !has(hits, 100012, 1));
    assert(has(hits, 100112, 1) && !has(hits, 100112, 3));
    assert(has(hits, 100134, 4, 1) && !has(hits, 100034, 3, 1));
    assert(has(hits, 100029, 2, 2));
    for (int slot = 5; slot <= 8; ++slot) {
        Moving m{{5,7}, slot, 42};
        const auto moved = shensha(n, 1, &m);
        assert(has(moved, 100024, slot));
        assert(!has(shensha(n, 0, &m), 100024, slot));
        assert(!has(shensha(n, 2, &m), 100024, slot));
        assert(has(moved, 100001, slot) && has(moved, 100101, slot));
        for (const auto& h : moved) {
            assert(h.target.slot == slot && h.target.node == 42 && h.target.hidden == -1);
            assert(!h.evidence.empty());
            for (auto ref : h.evidence) assert(ref.slot <= 4 && ref.node == 0);
            if (h.rule == 100101) assert(h.evidence[0].slot == 3 && h.evidence[0].part == 2);
        }
    }
    n[0] = {1,1};
    Moving horse{{2,6}, 7, 123};
    assert(has(shensha(n, 1, &horse), 100124, 7));
    assert(!has(shensha(n, 2, &horse), 100124, 7));
    n = {{{0,0}, {4,4}, {6,6}, {7,7}}};
    assert(has(shensha(n, 0), 100044, 3, 2));
    std::swap(n[0], n[1]);
    assert(!has(shensha(n, 0), 100044, 3, 2));
    n = {{{0,0}, {2,2}, {4,4}, {4,6}}};
    assert(has(shensha(n, 0), 100057, 3, 1));
    std::swap(n[2], n[3]);
    assert(!has(shensha(n, 0), 100057, 3, 1));
    n = {{{0,0}, {1,3}, {0,2}, {6,8}}};
    assert(has(shensha(n, 0), 100128, 4));
    Moving metal{{7,5}, 5, 15};
    const auto result = shensha(n, 0, &metal);
    assert(has(result, 100130, 5) && has(result, 100058, 5, 1));
    assert(!has(result, 100034, 5, 1));
}

void cycles() {
    constexpr std::u32string_view elements = U"金火木土金火水土金木水土火木水金火木土金火水土金木水土火木水";
    std::set<uint32_t> concepts, rules;
    auto record = [&](const Hits& hits) {
        std::set<std::vector<int>> keys;
        for (const auto& h : hits) {
            assert(h.id == 1000 + h.rule % 100 && h.id <= 1059);
            concepts.insert(h.id);
            rules.insert(h.rule);
            std::vector<int> key{int(h.rule), h.target.slot, h.target.part};
            for (auto ref : h.evidence) key.insert(key.end(), {ref.slot, ref.part});
            const bool fresh = keys.insert(key).second;
            assert(fresh);
        }
    };
    for (int i = 0; i < 60; ++i) {
        const auto e = elements[i / 2];
        const int school = e == U'金' ? 5 : e == U'火' ? 2 : e == U'木' ? 11 : 8;
        for (int j = 0; j < 60; ++j) {
            Natal n{{cycle(i), cycle(i + 1), cycle(j), cycle(j + 2)}};
            Moving m{cycle(j), 8, 77};
            const auto moved = shensha(n, 1, &m);
            const int empty = (10 - 2 * (i / 10));
            assert(has(moved, 100045, 8) == (j % 12 == empty || j % 12 == empty + 1));
            assert(has(moved, 100043, 8) == (j % 12 == school));
            record(moved);
            record(shensha(n, 2));
        }
    }
    record(shensha(Natal{{{0,0}, {4,4}, {6,6}, {7,7}}}, 0));
    record(shensha(Natal{{{0,0}, {2,2}, {4,4}, {4,6}}}, 0));
    assert(concepts.size() == 59 && rules.size() == 81);
}
}  // namespace

int main() {
    specific();
    cycles();
}
