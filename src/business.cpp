#include "business.hpp"
#include <algorithm>

namespace bazi {
namespace {
bool overlaps(const Period& a, const Period& b) {
    return a.begin < b.end && b.begin < a.end;
}

bool two_major_steps(const Relation& r) {
    uint32_t id = 0;
    for (const auto& p : r.participants) {
        if (p.ref.slot != 5) continue;
        if (id && id != p.ref.node) return true;
        id = p.ref.node;
    }
    return false;
}
} // namespace

bool expand(const Astronomy& sky, const Reading& reading, int slot, int first, int last,
            int month, Expansion& out) {
    uint32_t next = 1;
    const auto get = [&](int kind, int n, int m, Period& p) {
        return period(sky, reading.chart, reading.start, kind, n, m, p);
    };
    for (int n = first; n <= last; ++n) {
        const bool whole_year = slot == 8 && !month;
        for (int m = whole_year ? 1 : month; m <= (whole_year ? 12 : month); ++m) {
            Period p;
            if (!get(slot, n, m, p)) return false;
            out.nodes.push_back({p, next++, {}, {}});
        }
    }
    if (out.nodes.empty()) return false;
    if (slot >= 7 && reading.start.direction) {
        Period p;
        for (int n = 1; get(5, n, 0, p) && p.begin < out.nodes.back().span.end; ++n) {
            if (std::any_of(out.nodes.begin(), out.nodes.end(), [&](const auto& item) {
                    return overlaps(p, item.span);
                })) out.context.push_back({p, next++, {}, {}});
        }
    }
    if (slot == 8) {
        for (int year = first; year <= last; ++year) {
            Period p;
            if (!get(7, year, 0, p)) return false;
            if (p.end > out.nodes.front().span.begin) out.context.push_back({p, next++, {}, {}});
        }
    }
    for (auto& item : out.nodes) {
        std::vector<Moving> moving;
        for (const auto& ctx : out.context) {
            if (overlaps(item.span, ctx.span)) moving.push_back({ctx.span.pillar, ctx.span.slot, ctx.id});
        }
        moving.push_back({item.span.pillar, slot, item.id});
        auto& links = item.links;
        links = relations(reading.natal, reading.rules.order, moving);
        // A year may straddle a handover. Its two major steps never coexist.
        links.erase(std::remove_if(links.begin(), links.end(), two_major_steps), links.end());
        if (reading.rules.shen_sha == 1) item.hits = shensha(reading.natal, reading.sex, &moving.back());
    }
    return true;
}
} // namespace bazi
