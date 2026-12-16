#include "zone.hpp"

#include "time_zone_info.h"

#include <limits>
#include <string_view>

namespace bazi {
namespace {

constexpr cctz::civil_second epoch{1970, 1, 1};
constexpr int utc8 = 8 * 3600;

int use_fixed(int64_t wall_sec, BaziTime* out) {
    out->flags |= BAZI_FIXED;
    out->unix_sec[0] = wall_sec - utc8;
    out->offset_sec[0] = utc8;
    out->count = 1;
    out->selected = 0;
    return BAZI_OK;
}

}  // namespace

std::unique_ptr<Zones> Zones::load(const uint8_t* data, size_t size) {
    auto result = std::unique_ptr<Zones>(new Zones);
    if (!result->pack_.load(data, size)) return nullptr;
    return result;
}

const char* Zones::version() const {
    return pack_.version.c_str();
}

int Zones::resolve(int region, bool fixed, int fold, int64_t wall_sec, BaziTime* out) const {
    if (!out) return BAZI_INVALID;
    out->selected = -1;
    if (region < BAZI_MAINLAND || region > BAZI_TAIWAN ||
        fold < BAZI_REJECT || fold > BAZI_LATER) return BAZI_INVALID;
    if (wall_sec < std::numeric_limits<int64_t>::min() + utc8) return BAZI_RANGE;

    const auto civil = epoch + wall_sec;
    const int first_year = region == BAZI_MAINLAND ? 1950 : 1949;
    if (!fixed && civil.year() < first_year) return use_fixed(wall_sec, out);

    const auto& zone = *pack_.zones[static_cast<size_t>(region - 1)];
    using Lookup = cctz::time_zone::civil_lookup;
    const auto match = zone.MakeTime(civil);
    // In a gap, pre/post are hypothetical conversions. Probe the two real
    // instants bordering the jump instead, including for a fixed override.
    const bool gap = match.kind == Lookup::SKIPPED;
    const auto first = zone.BreakTime(gap ? match.trans - cctz::seconds{1} : match.pre);
    const auto second = match.kind == Lookup::UNIQUE ? first :
                        zone.BreakTime(gap ? match.trans : match.post);
    if (first.is_dst || second.is_dst) out->flags |= BAZI_DST_WINDOW;
    if (fixed) return use_fixed(wall_sec, out);

    // TZif uses -00 for an unspecified local offset, not a UTC observation.
    if (std::string_view(first.abbr) == "-00" || std::string_view(second.abbr) == "-00") {
        return BAZI_UNSPECIFIED;
    }
    out->offset_sec[0] = first.offset;
    out->is_dst[0] = first.is_dst;
    if (match.kind != Lookup::UNIQUE) {
        out->transition_sec = match.trans.time_since_epoch().count();
        out->offset_sec[1] = second.offset;
        out->is_dst[1] = second.is_dst;
        if (gap) {
            out->flags |= BAZI_SKIPPED;
            return BAZI_GAP;
        }
    }
    out->unix_sec[0] = match.pre.time_since_epoch().count();
    out->count = 1;
    if (match.kind == Lookup::REPEATED) {
        out->flags |= BAZI_REPEATED;
        out->unix_sec[1] = match.post.time_since_epoch().count();
        out->count = 2;
        if (fold == BAZI_REJECT) return BAZI_FOLD;
    }
    out->selected = out->count == 2 && fold == BAZI_LATER ? 1 : 0;
    if (out->is_dst[out->selected]) out->flags |= BAZI_DST_APPLIED;
    return BAZI_OK;
}

}  // namespace bazi
