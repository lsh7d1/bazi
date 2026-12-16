#include "shensha.hpp"

#include <algorithm>
#include <string_view>
#include <tuple>

namespace bazi {
namespace {
using Text = std::u32string_view;
constexpr Text stems = U"甲乙丙丁戊己庚辛壬癸";
constexpr Text branches = U"子丑寅卯辰巳午未申酉戌亥";
constexpr int pillar = 1, stem = 2, branch = 3;

bool contains(Text set, char32_t c) { return set.find(c) != Text::npos; }

bool listed(Text pairs, BaziPillar p) {
    for (size_t i = 0; i + 1 < pairs.size(); i += 2)
        if (pairs[i] == stems[p.stem] && pairs[i + 1] == branches[p.branch]) return true;
    return false;
}

// A column may offer multiple alternatives for the same stem.
struct StemRule {
    uint32_t number;
    Text first, second = {};
    bool matches(int s, char32_t b) const {
        if (first[s] == b || (!second.empty() && second[s] == b)) return true;
        return number == 2 && (s == 4 || s == 5) && contains(U"戌未", b);
    }
};
constexpr StemRule shared[] = {
    {1, U"丑子亥亥丑子丑午巳巳", U"未申酉酉未申未寅卯卯"},
    {2, U"子子卯卯辰辰寅寅巳巳", U"午午酉酉丑丑亥亥申申"},
    {3, U"巳午申酉申酉亥子寅卯"}, {4, U"戌亥丑寅丑寅辰巳未申"},
    {5, U"辰巳未申未申戌亥丑寅"}, {54, U"巳午巳午申酉亥子寅卯"},
    {55, U"寅卯寅亥申未午巳辰卯", U"子丑子------丑"},
};
constexpr StemRule dayOnly[] = {
    {6, U"寅卯巳午巳午申酉亥子"}, {7, U"卯寅午巳午巳酉申子亥"},
    {8, U"酉申子亥子亥卯寅午巳"}, {9, U"酉戌未申巳午辰卯亥寅"},
    {10, U"午申寅未辰辰戌酉子申"},
};
struct Table { uint32_t number; Text values; };
// Columns: 申子辰、巳酉丑、寅午戌、亥卯未.
constexpr Table triples[] = {
    {11, U"寅亥申巳"}, {12, U"子酉午卯"}, {13, U"辰丑戌未"},
    {14, U"巳寅亥申"}, {15, U"亥申巳寅"}, {17, U"酉午卯子"},
};
constexpr Table days[] = {
    {34, U"乙丑癸酉己巳"}, {35, U"甲辰乙巳丙申丁亥戊戌己丑庚辰辛巳壬申癸亥"},
    {36, U"甲辰乙亥丙辰丁酉戊午庚寅庚戌辛亥壬寅癸未"},
    {37, U"丙子丁丑戊寅辛卯壬辰癸巳丙午丁未戊申辛酉壬戌癸亥"},
    {38, U"丁酉戊子戊午己卯己酉辛卯辛酉壬子壬午"},
    {39, U"庚辰庚戌壬辰戊戌"}, {40, U"丙午丁未戊子戊午己丑己未"},
    {41, U"甲寅乙卯丁未戊戌己未庚申辛酉癸丑"},
    {42, U"甲寅乙巳丙午丁巳戊申戊午辛亥壬子"},
};
constexpr Table seasonal[] = {
    {48, U"乙卯丙午辛酉壬子"}, {49, U"辛卯戊午癸酉丙子"},
    {52, U"戊寅甲午戊申甲子"}, {53, U"庚申壬子甲寅丙午"},
    {153, U"辛酉癸亥乙卯丁巳"},
};

auto key(const Ref& r) { return std::make_tuple(r.slot, r.part, r.hidden, r.node); }
bool before(const Hit& a, const Hit& b) {
    auto x = std::make_tuple(a.id, a.rule, key(a.target));
    auto y = std::make_tuple(b.id, b.rule, key(b.target));
    if (x != y) return x < y;
    return std::lexicographical_compare(a.evidence.begin(), a.evidence.end(),
        b.evidence.begin(), b.evidence.end(), [](Ref l, Ref r) { return key(l) < key(r); });
}
}  // namespace

std::vector<Hit> shensha(const Natal& n, int sex, const Moving* moving) {
    std::vector<Hit> out;
    const auto year = n[0], day = n[2];
    const int y = year.branch, m = n[1].branch;
    const int season = (m + 10) % 12 / 3;  // 春夏秋冬
    const int element = (year.stem / 2 + y / 2 % 3 + 1) % 5;  // 年纳音：木金水火土
    const Ref yearP{1, pillar}, yearB{1, branch}, monthB{2, branch}, dayP{3, pillar};
    // 1..59 identify primary rules; 101..159 denote alternate bases.
    auto add = [&](uint32_t r, Ref target, std::initializer_list<Ref> basis) {
        out.push_back({1000 + r % 100, 100000 + r, target, basis});
    };
    auto match = [&](BaziPillar p, int slot, uint32_t node) {
        const Ref B{slot, branch, -1, node}, S{slot, stem, -1, node}, P{slot, pillar, -1, node};
        const int b = p.branch;
        const auto z = branches[b], g = stems[p.stem];
        for (int source : {1, 3}) {
            const auto base = n[source - 1];
            const uint32_t offset = source == 1 ? 0 : 100;
            for (const auto& r : shared)
                if (r.matches(base.stem, z)) add(r.number + offset, B, {{source, stem}});
            if (source == slot) continue;
            const int a = base.branch;
            for (const auto& r : triples)
                if (r.values[a % 4] == z) add(r.number + offset, B, {{source, branch}});
            if ((a == 4 || a == 5 || a == 10 || a == 11) && b == (a ^ 1))
                add(16 + offset, B, {{source, branch}});
            // The two unused branches immediately precede the start of the ten-day cycle.
            if ((a - base.stem - b + 24) % 12 == 1 || (a - base.stem - b + 24) % 12 == 2)
                add(45 + offset, B, {{source, pillar}});
        }
        for (const auto& r : dayOnly)
            if (r.matches(day.stem, z)) add(r.number, B, {{3, stem}});
        if (slot != 1) {
            const int delta = (b - y + 12) % 12;
            const int group = ((y + 1) % 12) / 3;
            if (z == U"午卯子酉"[y % 4]) add(18, B, {yearB});
            if (z == U"寅巳申亥"[group]) add(19, B, {yearB});
            if (z == U"戌丑辰未"[group]) add(20, B, {yearB});
            if (delta == 3 || delta == 9) add(21, B, {yearB});
            if ((y + b) % 12 == 9) add(22, B, {yearB});
            if ((y + b) % 12 == 3) add(23, B, {yearB});
            if (sex == 1 || sex == 2) {
                const bool forward = (year.stem % 2 == 0) == (sex == 1);
                if (delta == (forward ? 7 : 5)) add(forward ? 24 : 124, B, {yearP});
            }
            if (delta == 9) add(25, B, {yearB});
            if (delta == 10) add(26, B, {yearB});
            if (delta == 2) add(27, B, {yearB});
            if (z == U"亥巳申寅申"[element]) add(43, B, {yearP});
            if (z == U"寅申亥巳亥"[element]) add(50, B, {yearP});
            if (listed(Text(U"己亥辛巳甲申丙寅戊申").substr(2 * element, 2), p)) add(58, P, {yearP});
            if (listed(Text(U"庚寅壬申癸亥乙巳丁亥").substr(2 * element, 2), p)) add(59, P, {yearP});
        }
        if (slot == 3 || moving) {
            if (element == 3 && contains(U"戌亥", z)) add(46, B, {yearP});
            if ((element == 2 || element == 4) && contains(U"辰巳", z)) add(47, B, {yearP});
        }
        auto virtue = [&](uint32_t number, char32_t value) {
            if (g == value) add(number, S, {monthB});
            if (z == value) add(number + 100, B, {monthB});
        };
        virtue(28, U"巳庚丁申壬辛亥甲癸寅丙乙"[m]);
        virtue(29, U"壬庚丙甲"[m % 4]);
        virtue(30, U"申乙壬巳丁丙寅己戊亥辛庚"[m]);
        virtue(31, U"丁乙辛己"[m % 4]);
        if ((b + 1) % 12 == m) add(32, B, {monthB});
        if (z == U"午子丑未寅申卯酉辰戌巳亥"[m]) add(33, B, {monthB});
        if (slot == 3 || slot == 4) {
            if (contains(season % 2 == 0 ? U"寅子" : U"卯未辰", z)) add(51, B, {monthB});
            constexpr Text children[] = {U"午卯", U"午卯", U"酉戌", U"酉戌", U"辰巳"};
            if (contains(children[element], z)) add(151, B, {yearP});
        }
        // 德、秀须分见于两干；引动时动态干可任一方。
        constexpr Text de[] = {U"壬癸戊己", U"庚辛", U"丙丁", U"甲乙"};
        constexpr Text xiu[] = {U"丙辛甲己", U"乙庚", U"戊癸", U"丁壬"};
        for (int i = 0; i < 4; ++i) {
            if (slot == i + 1) continue;
            const auto other = stems[n[i].stem];
            if (contains(xiu[m % 4], g) && contains(de[m % 4], other))
                add(56, S, {monthB, {i + 1, stem}});
            if (moving && contains(de[m % 4], g) && contains(xiu[m % 4], other))
                add(156, S, {monthB, {i + 1, stem}});
        }
    };
    if (moving) {
        match(moving->pillar, moving->slot, moving->node);
    } else {
        for (int i = 0; i < 4; ++i) match(n[i], i + 1, 0);
        for (auto r : days)
            if (listed(r.values, day)) add(r.number, dayP, {dayP});
        if (listed(days[0].values, n[3])) add(134, {4, pillar}, {{4, pillar}});
        for (auto r : seasonal)
            if (listed(r.values.substr(2 * season, 2), day)) add(r.number, dayP, {monthB, dayP});
        for (int i : {0, 1}) {
            const char32_t seq[] = {stems[n[i].stem], stems[n[i+1].stem], stems[n[i+2].stem]};
            const Text three(seq, 3);
            if (three == U"甲戊庚" || three == U"乙丙丁" || three == U"壬癸辛")
                add(44, {i+3, stem}, {{i+1, stem}, {i+2, stem}, {i+3, stem}});
        }
        const auto hour = n[3];
        if (hour.stem == day.stem &&
            ((day.stem == 9 && ((day.branch == 1 && hour.branch == 11) ||
                                (day.branch == 11 && hour.branch == 1))) ||
             (day.stem == 3 && day.branch == 5 && hour.branch == 7) ||
             (day.stem == 5 && day.branch == 7 && hour.branch == 5) ||
             (day.stem == 4 && day.branch == 4 && hour.branch == 6)))
            add(57, dayP, {dayP, {4, pillar}});
    }
    std::sort(out.begin(), out.end(), before);
    out.erase(std::unique(out.begin(), out.end(), [](const Hit& a, const Hit& b) {
        return !before(a, b) && !before(b, a);
    }), out.end());
    return out;
}
}  // namespace bazi
