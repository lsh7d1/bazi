#include "tzpack.hpp"

#include "time_zone_info.h"
#include "tzfile.h"

#include <algorithm>
#include <cstring>
#include <string_view>
#include <utility>
#include <vector>

namespace bazi {
namespace {

constexpr std::array<std::string_view, 4> kRegions{
    "Asia/Shanghai", "Asia/Hong_Kong", "Asia/Macau", "Asia/Taipei"
};
constexpr std::size_t kMaxBytes = 16 * 1024 * 1024;
constexpr std::size_t kPackHeaderSize = 48;
constexpr std::size_t kVersionSize = 16;
constexpr std::size_t kEntryPrefixSize = 12;
constexpr std::size_t kMaxEntries = 4096;
constexpr std::size_t kMaxIdSize = 127;
constexpr std::size_t kMaxZoneSize = 256 * 1024;
constexpr std::uint16_t kZone = 0;
constexpr std::uint16_t kAlias = 1;

struct PackedEntry {
    std::string_view id;
    std::size_t target_or_offset;
    std::size_t payload_size;
    std::uint16_t kind;
};

std::uint16_t read_le16(const std::uint8_t* p) noexcept {
    return static_cast<std::uint16_t>(p[0] | (std::uint16_t{p[1]} << 8));
}

std::uint32_t read_le32(const std::uint8_t* p) noexcept {
    return std::uint32_t{p[0]} | (std::uint32_t{p[1]} << 8) |
           (std::uint32_t{p[2]} << 16) | (std::uint32_t{p[3]} << 24);
}

std::uint32_t read_be32(const std::uint8_t* p) noexcept {
    return (std::uint32_t{p[0]} << 24) | (std::uint32_t{p[1]} << 16) |
           (std::uint32_t{p[2]} << 8) | std::uint32_t{p[3]};
}

std::int64_t read_signed_be(const std::uint8_t* p, std::size_t width) noexcept {
    // Sign-extend the first byte, then shift in the rest without signed shifts.
    std::int64_t value = static_cast<int>(p[0]) - (p[0] >= 0x80 ? 0x100 : 0);
    for (std::size_t i = 1; i < width; ++i) {
        value = 0x100 * value + p[i];
    }
    return value;
}

bool is_digit(char ch) noexcept { return ch >= '0' && ch <= '9'; }
bool is_lower(char ch) noexcept { return ch >= 'a' && ch <= 'z'; }

std::string_view pack_version(const std::uint8_t* p) noexcept {
    const auto* end = p + kVersionSize;
    const auto* nul = std::find(p, end, std::uint8_t{0});
    if (nul - p < 5 || nul == end ||
        !std::all_of(nul, end, [](std::uint8_t ch) { return ch == 0; }) ||
        !std::all_of(p, p + 4, [](std::uint8_t ch) { return ch >= '0' && ch <= '9'; }) ||
        !std::all_of(p + 4, nul, [](std::uint8_t ch) { return ch >= 'a' && ch <= 'z'; })) {
        return {};
    }
    return {reinterpret_cast<const char *>(p), static_cast<std::size_t>(nul - p)};
}

bool valid_id(std::string_view id) noexcept {
    for (;;) {
        const auto slash = id.find('/');
        const auto segment = id.substr(0, slash);
        if (segment.empty() || segment == "." || segment == ".." ||
            !std::all_of(segment.begin(), segment.end(), [](char ch) {
                return is_digit(ch) || is_lower(ch) || (ch >= 'A' && ch <= 'Z') ||
                       ch == '_' || ch == '+' || ch == '-' || ch == '.';
            })) {
            return false;
        }
        if (slash == std::string_view::npos) return true;
        id.remove_prefix(slash + 1);
    }
}

constexpr std::size_t kTzifHeaderSize = 44;
constexpr std::size_t kTzifTypeSize = 6;
constexpr std::int64_t kMaxTransitionTime = std::int64_t{1} << 59;

// Validate and advance over either the 32-bit compatibility block (which CCTZ
// skips) or the 64-bit block. Apply CCTZ's count and time bounds before it sees
// the file, including for the otherwise skipped block.
bool check_tzif_block(const std::uint8_t*& p, const std::uint8_t* end,
                      std::uint8_t version, std::size_t time_width) noexcept {
    if (static_cast<std::size_t>(end - p) < kTzifHeaderSize ||
        std::memcmp(p, TZ_MAGIC, 4) != 0 || p[4] != version ||
        !std::all_of(p + 5, p + 20, [](std::uint8_t ch) { return ch == 0; })) {
        return false;
    }
    const std::size_t ut_count = read_be32(p + 20);
    const std::size_t std_count = read_be32(p + 24);
    const std::size_t leap_count = read_be32(p + 28);
    const std::size_t time_count = read_be32(p + 32);
    const std::size_t type_count = read_be32(p + 36);
    const std::size_t abbr_count = read_be32(p + 40);
    if (leap_count != 0 || time_count > TZ_MAX_TIMES ||
        type_count == 0 || type_count > TZ_MAX_TYPES ||
        abbr_count == 0 || abbr_count > TZ_MAX_CHARS ||
        (ut_count != 0 && ut_count != type_count) ||
        (std_count != 0 && std_count != type_count)) {
        return false;
    }
    // The validated count caps make each product and the sum fit in size_t.
    const std::size_t block_size = kTzifHeaderSize + time_count * (time_width + 1) +
                                   type_count * kTzifTypeSize + abbr_count +
                                   std_count + ut_count;
    if (block_size > static_cast<std::size_t>(end - p)) return false;

    const auto* times = p + kTzifHeaderSize;
    const auto* indices = times + time_count * time_width;
    const auto* types = indices + time_count;
    const auto* abbreviations = types + type_count * kTzifTypeSize;
    const auto* standard = abbreviations + abbr_count;
    const auto* ut = standard + std_count;

    std::int64_t previous = 0;
    for (std::size_t i = 0; i < time_count; ++i) {
        const auto time = read_signed_be(times + i * time_width, time_width);
        if (time < -kMaxTransitionTime || time > kMaxTransitionTime ||
            (i != 0 && time <= previous) || indices[i] >= type_count) {
            return false;
        }
        previous = time;
    }
    for (std::size_t i = 0; i < type_count; ++i) {
        const auto* type = types + i * kTzifTypeSize;
        const auto offset = read_signed_be(type, 4);
        if (offset <= -25 * 3600 || offset >= 26 * 3600 ||
            type[4] > 1 || type[5] >= abbr_count) {
            return false;
        }
    }
    // One final NUL terminates every referenced suffix within this area.
    if (abbreviations[abbr_count - 1] != 0 ||
        !std::all_of(standard, ut, [](std::uint8_t flag) { return flag <= 1; })) {
        return false;
    }
    for (std::size_t i = 0; i < ut_count; ++i) {
        if (ut[i] > 1 || (ut[i] != 0 && (std_count == 0 || standard[i] == 0))) {
            return false;
        }
    }
    p += block_size;
    return true;
}

bool valid_tzif(const std::uint8_t* p, std::size_t size) noexcept {
    if (size < kTzifHeaderSize) return false;
    const auto* end = p + size;
    const auto version = p[4];
    if (version != '2' && version != '3' && version != '4') return false;
    if (!check_tzif_block(p, end, version, 4) || !check_tzif_block(p, end, version, 8)) {
        return false;
    }
    // CCTZ parses the optional POSIX rule. Require exactly the delimited ASCII
    // string, with no embedded NUL/newline or trailing data it might ignore.
    return end - p >= 2 && p[0] == '\n' && end[-1] == '\n' &&
           std::all_of(p + 1, end - 1, [](std::uint8_t ch) { return ch >= 0x21 && ch <= 0x7e; });
}

class MemoryZoneInfoSource final : public cctz::ZoneInfoSource {
public:
    MemoryZoneInfoSource(const std::uint8_t* data, std::size_t size) noexcept
        : next_(data), remaining_(size) {}

    std::size_t Read(void* out, std::size_t size) noexcept override {
        const std::size_t count = std::min(size, remaining_);
        if (count != 0) {
            std::memcpy(out, next_, count);
            next_ += count;
            remaining_ -= count;
        }
        return count;
    }

    int Skip(std::size_t offset) noexcept override {
        if (offset > remaining_) return -1;
        next_ += offset;
        remaining_ -= offset;
        return 0;
    }

private:
    const std::uint8_t* next_;
    std::size_t remaining_;
};

}  // namespace

TzPack::TzPack() = default;
TzPack::~TzPack() = default;

bool TzPack::load(const std::uint8_t* data, std::size_t size) {
    if (data == nullptr || size < kPackHeaderSize || size > kMaxBytes) return false;
    // Preflight and CCTZ both read the same bounded snapshot. Retain only the
    // four regional zone objects and the version, not any source bytes.
    const std::vector<std::uint8_t> bytes(data, data + size);
    const auto* begin = bytes.data();
    if (std::memcmp(begin, "ASTRTZPK", 8) != 0 ||
        read_le32(begin + 8) != 1 || read_le32(begin + 12) != 1 ||
        read_le32(begin + 24) != size) {
        return false;
    }
    const std::size_t entry_count = read_le32(begin + 16);
    const std::size_t zone_count = read_le32(begin + 20);
    const std::size_t index_end = read_le32(begin + 28);
    const auto release = pack_version(begin + 32);
    if (entry_count == 0 || entry_count > kMaxEntries ||
        zone_count < kRegions.size() || zone_count > entry_count || release.empty() ||
        index_end < kPackHeaderSize || index_end > size ||
        entry_count > (index_end - kPackHeaderSize) / (kEntryPrefixSize + 1)) {
        return false;
    }

    std::vector<PackedEntry> index;
    index.reserve(entry_count);
    std::size_t pos = kPackHeaderSize;
    std::size_t next_payload = index_end;
    std::size_t seen_zones = 0;
    for (std::size_t i = 0; i < entry_count; ++i) {
        if (index_end - pos < kEntryPrefixSize) return false;
        const auto* record = begin + pos;
        const std::size_t id_size = read_le16(record);
        const auto kind = read_le16(record + 2);
        const std::size_t target_or_offset = read_le32(record + 4);
        const std::size_t payload_size = read_le32(record + 8);
        pos += kEntryPrefixSize;
        if (id_size == 0 || id_size > kMaxIdSize || id_size > index_end - pos) {
            return false;
        }
        const std::string_view id(reinterpret_cast<const char *>(begin + pos), id_size);
        if (!valid_id(id) || (!index.empty() && id <= index.back().id)) return false;
        pos += id_size;

        if (kind == kZone) {
            if (target_or_offset != next_payload || payload_size == 0 ||
                payload_size > kMaxZoneSize || payload_size > size - next_payload) {
                return false;
            }
            next_payload += payload_size;
            ++seen_zones;
        } else if (kind != kAlias || target_or_offset >= entry_count || payload_size != 0) {
            return false;
        }
        index.push_back({id, target_or_offset, payload_size, kind});
    }
    if (pos != index_end || seen_zones != zone_count || next_payload != size) return false;

    for (const auto& entry : index) {
        if (entry.kind == kAlias) {
            if (index[entry.target_or_offset].kind != kZone) return false;
        } else if (!valid_tzif(begin + entry.target_or_offset, entry.payload_size)) {
            return false;
        }
    }

    // A Link cannot supply an independent history for a required region.
    decltype(zones) decoded;
    for (const auto& entry : index) {
        if (entry.kind != kZone) continue;
        MemoryZoneInfoSource source(begin + entry.target_or_offset, entry.payload_size);
        auto zone = cctz::TimeZoneInfo::MakeFromSource(&source);
        if (!zone) return false;
        auto it = std::find(kRegions.begin(), kRegions.end(), entry.id);
        if (it != kRegions.end()) {
            decoded[static_cast<std::size_t>(it - kRegions.begin())] = std::move(zone);
        }
    }
    for (const auto& zone : decoded) {
        if (!zone) return false;
    }
    version.assign(release);
    zones = std::move(decoded);
    return true;
}

}  // namespace bazi
