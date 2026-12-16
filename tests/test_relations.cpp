#include "relations.hpp"
#include <algorithm>
#include <cstdlib>
#include <iostream>
#include <set>
#include <tuple>

#define CHECK(x) do { if (!(x)) { std::cerr << __LINE__ << ": " #x << '\n'; std::abort(); } } while (false)

namespace {
using namespace bazi;
using Position = std::tuple<int, int, uint32_t, int, int>;
using Row = std::tuple<uint32_t, uint32_t, std::vector<Position>, int>;

std::vector<Row> rows(const std::vector<Relation>& result, uint32_t current = 0) {
    std::vector<Row> out;
    for (const auto& r : result) {
        std::vector<Position> refs;
        bool included = !current;
        for (const auto& p : r.participants) {
            const auto& f = p.ref;
            included |= current == f.node;
            refs.emplace_back(p.role, f.slot, f.node, f.part, f.hidden);
        }
        CHECK(included && std::is_sorted(refs.begin(), refs.end()));
        out.emplace_back(r.id, r.rule, refs, r.element);
    }
    CHECK(std::is_sorted(out.begin(), out.end()));
    CHECK(std::adjacent_find(out.begin(), out.end()) == out.end());
    return out;
}

int count(const std::vector<Relation>& result, uint32_t id) {
    return std::count_if(result.begin(), result.end(), [id](const Relation& r) { return r.id == id; });
}

void positions() {
    const Natal natal{{{0, 0}, {0, 0}, {4, 4}, {4, 4}}};
    const auto base = relations(natal, 1);
    CHECK(count(base, 1009) == 1 && count(base, 1013) == 4);
    CHECK(count(base, 1011) == 0 && count(base, 1003) == 4);
    CHECK(rows(base) == rows(relations(natal, 1)));
    const Moving luck{{6, 8}, 5, 17}, year{{8, 0}, 7, 23}, month{{4, 4}, 8, 41};
    const auto moving = relations(natal, 1, {luck, year, month});
    CHECK(count(moving, 1011) == 3 && count(moving, 1009) == 2);
    const auto canonical = rows(moving, 41);
    CHECK(canonical == rows(relations(natal, 1, {year, month, luck, year, month}), 41));
    CHECK(std::count(canonical.begin(), canonical.end(), Row{1011, 201101,
          {{1, 1, 0, 3, -1}, {1, 5, 17, 3, -1}, {1, 8, 41, 3, -1}}, 4}) == 1);
    const auto duplicate = relations(natal, 1, {month, {{4, 4}, 8, 42}});
    CHECK(count(duplicate, 1009) == 3);
    rows(duplicate, 42);
}

void roles() {
    const Natal natal{{{0, 2}, {6, 8}, {1, 5}, {5, 3}}};
    const auto r = relations(natal, 1);
    CHECK(count(r, 1008) == 3 && count(r, 1010) == 1);
    CHECK(count(r, 1002) == 1 && count(r, 1004) == 1 && count(r, 1007) == 1);
    const auto data = rows(r);
    CHECK(std::count(data.begin(), data.end(), Row{1008, 200805, {{2, 2, 0, 3, -1}, {3, 1, 0, 3, -1}}, -1}) == 1);
    CHECK(std::count(data.begin(), data.end(), Row{1003, 200304, {{2, 2, 0, 2, -1}, {3, 1, 0, 2, -1}}, -1}) == 1);
    for (int order : {1, 2}) {
        const auto entries = rows(relations(natal, order));
        auto has = [&](Row row) { return std::binary_search(entries.begin(), entries.end(), row); };
        CHECK(has({1014, 201401, {{2, 3, 0, 4, order}, {3, 2, 0, 2, -1}}, 3}));
        CHECK(has({1015, 201501, {{2, 2, 0, 2, -1}, {3, 3, 0, 4, order}}, 3}));
        CHECK(has({1015, 201501, {{2, 1, 0, 2, -1}, {3, 4, 0, 4, 0}}, 0}));
        CHECK(!has({1014, 201401, {{2, 4, 0, 4, 0}, {3, 1, 0, 2, -1}}, 0}));
        CHECK(has({1014, 201401, {{2, 1, 0, 4, 0}, {3, 1, 0, 2, -1}}, 0}));
    }
}

void coverage() {
    std::set<uint32_t> rules;
    for (int a = 0; a < 12; ++a)
        for (int b = 0; b < 12; ++b)
            for (int c = 0; c < 12; ++c) {
                const Natal chart{{{a % 10, a}, {b % 10, b}, {c % 10, c}, {9, 3}}};
                for (const auto& r : relations(chart, 1)) {
                    rules.insert(r.rule);
                    CHECK(r.rule / 100 == 1000 + r.id);
                    CHECK(r.participants.size() == (r.id >= 1010 && r.id <= 1012 ? 3u : 2u));
                }
            }
    CHECK(rules.size() == 70);
}
}  // namespace

int main() {
    positions();
    roles();
    coverage();
}
