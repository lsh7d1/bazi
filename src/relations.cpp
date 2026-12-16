#include "relations.hpp"
#include "traits.hpp"
#include <algorithm>
#include <tuple>

namespace bazi {
namespace {
enum Role { member = 1, source, target };
enum Part { stem = 2, branch, hidden };

struct Pair {
    uint32_t id, rule;
    int a, b, element = -1;
};

constexpr Pair stem_pairs[] = {
    {1001, 200101, 0, 5, 2}, {1001, 200102, 1, 6, 3}, {1001, 200103, 2, 7, 4},
    {1001, 200104, 3, 8, 0}, {1001, 200105, 4, 9, 1},
    {1002, 200201, 0, 6}, {1002, 200202, 1, 7}, {1002, 200203, 2, 8}, {1002, 200204, 3, 9},
};

constexpr Pair branch_pairs[] = {
    {1004, 200401, 0, 1, 2}, {1004, 200402, 2, 11, 0}, {1004, 200403, 3, 10, 1},
    {1004, 200404, 4, 9, 3}, {1004, 200405, 5, 8, 4}, {1004, 200406, 6, 7, 2},
    {1005, 200501, 0, 6}, {1005, 200502, 1, 7}, {1005, 200503, 2, 8},
    {1005, 200504, 3, 9}, {1005, 200505, 4, 10}, {1005, 200506, 5, 11},
    {1006, 200601, 0, 7}, {1006, 200602, 1, 6}, {1006, 200603, 2, 5},
    {1006, 200604, 3, 4}, {1006, 200605, 8, 11}, {1006, 200606, 9, 10},
    {1007, 200701, 0, 9}, {1007, 200702, 1, 4}, {1007, 200703, 2, 11},
    {1007, 200704, 3, 6}, {1007, 200705, 5, 8}, {1007, 200706, 7, 10},
    {1009, 200901, 4, 4}, {1009, 200902, 6, 6}, {1009, 200903, 9, 9}, {1009, 200904, 11, 11},
    {1013, 201301, 8, 0, 4}, {1013, 201302, 0, 4, 4}, {1013, 201303, 11, 3, 0},
    {1013, 201304, 3, 7, 0}, {1013, 201305, 2, 6, 1}, {1013, 201306, 6, 10, 1},
    {1013, 201307, 5, 9, 3}, {1013, 201308, 9, 1, 3},
};

constexpr Pair punishments[] = {
    {1008, 200801, 0, 3}, {1008, 200802, 3, 0},
    {1008, 200803, 2, 5}, {1008, 200804, 5, 8}, {1008, 200805, 8, 2},
    {1008, 200806, 1, 10}, {1008, 200807, 10, 7}, {1008, 200808, 7, 1},
};

struct Triple {
    uint32_t id, rule;
    std::array<int, 3> branches;  // ascending
    int element = -1;
};

constexpr Triple triples[] = {
    {1010, 201001, {2, 5, 8}}, {1010, 201002, {1, 7, 10}},
    {1011, 201101, {0, 4, 8}, 4}, {1011, 201102, {3, 7, 11}, 0},
    {1011, 201103, {2, 6, 10}, 1}, {1011, 201104, {1, 5, 9}, 3},
    {1012, 201201, {2, 3, 4}, 0}, {1012, 201202, {5, 6, 7}, 1},
    {1012, 201203, {8, 9, 10}, 3}, {1012, 201204, {0, 1, 11}, 4},
};

Participant at(const Moving& p, Part part, Role role = member, int index = -1) {
    return {{p.slot, part, index, p.node}, role};
}

auto key(const Participant& p) {
    return std::tie(p.role, p.ref.slot, p.ref.node, p.ref.part, p.ref.hidden);
}

bool before(const Relation& a, const Relation& b) {
    if (a.id != b.id) return a.id < b.id;
    if (a.rule != b.rule) return a.rule < b.rule;
    return std::lexicographical_compare(a.participants.begin(), a.participants.end(),
                                        b.participants.begin(), b.participants.end(),
                                        [](const auto& x, const auto& y) { return key(x) < key(y); });
}

void directed(std::vector<Relation>& out, const Moving& a, const Moving& b, int order) {
    const int element = stem_element(a.pillar.stem);
    const auto stems = hidden_stems(b.pillar.branch, order);
    for (int i = 0; i < 3 && stems[i] >= 0; ++i) {
        if (stems[i] == a.pillar.stem)
            out.push_back({1014, 201401, {at(b, hidden, source, i), at(a, stem, target)}, element});
        if (stem_element(stems[i]) == element)
            out.push_back({1015, 201501, {at(a, stem, source), at(b, hidden, target, i)}, element});
    }
    if (&a == &b) return;
    if ((element + 2) % 5 == stem_element(b.pillar.stem))
        out.push_back({1003, 200301u + static_cast<uint32_t>(element), {at(a, stem, source), at(b, stem, target)}});
    for (const auto& p : punishments)
        if (p.a == a.pillar.branch && p.b == b.pillar.branch)
            out.push_back({p.id, p.rule, {at(a, branch, source), at(b, branch, target)}});
}
}  // namespace

std::vector<Relation> relations(const Natal& natal, int order, const std::vector<Moving>& moving) {
    std::vector<Moving> positions;
    for (int i = 0; i < 4; ++i) positions.push_back({natal[i], i + 1, 0});
    for (const auto& p : moving) {
        // Keep the last occurrence so the queried node remains last.
        const auto same = [&](const Moving& q) { return p.slot == q.slot && p.node == q.node; };
        const auto prior = std::find_if(positions.begin() + 4, positions.end(), same);
        if (prior != positions.end()) positions.erase(prior);
        positions.push_back(p);
    }
    std::vector<Relation> out;
    // Enumerate each subset once by its last position. Only the final one is new in moving mode.
    for (size_t i = moving.empty() ? 0 : positions.size() - 1; i < positions.size(); ++i) {
        const auto& a = positions[i];
        directed(out, a, a, order);
        for (size_t j = 0; j < i; ++j) {
            const auto& b = positions[j];
            directed(out, a, b, order);
            directed(out, b, a, order);
            auto pairs = [&](const auto& rules, Part part, int x, int y) {
                for (const auto& p : rules)
                    if ((x == p.a && y == p.b) || (x == p.b && y == p.a))
                        out.push_back({p.id, p.rule, {at(a, part), at(b, part)}, p.element});
            };
            pairs(stem_pairs, stem, a.pillar.stem, b.pillar.stem);
            pairs(branch_pairs, branch, a.pillar.branch, b.pillar.branch);
            for (size_t k = 0; k < j; ++k) {
                const auto& c = positions[k];
                std::array<int, 3> values{a.pillar.branch, b.pillar.branch, c.pillar.branch};
                std::sort(values.begin(), values.end());
                for (const auto& t : triples)
                    if (values == t.branches)
                        out.push_back({t.id, t.rule, {at(a, branch), at(b, branch), at(c, branch)}, t.element});
            }
        }
    }
    for (auto& r : out)
        std::sort(r.participants.begin(), r.participants.end(),
                  [](const auto& a, const auto& b) { return key(a) < key(b); });
    std::sort(out.begin(), out.end(), before);
    return out;
}
}  // namespace bazi
