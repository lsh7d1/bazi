#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>

namespace cctz {
class TimeZoneInfo;
}

namespace bazi {

struct TzPack {
    TzPack();
    ~TzPack();
    bool load(const std::uint8_t* data, std::size_t size);

    std::string version;
    // Indexed by Bazi region - 1. No references to the source bytes survive load().
    std::array<std::unique_ptr<const cctz::TimeZoneInfo>, 4> zones;
};

}  // namespace bazi
