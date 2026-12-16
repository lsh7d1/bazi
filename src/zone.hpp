#pragma once

#include "bazi.h"
#include "tzpack.hpp"

namespace bazi {

class Zones {
public:
    static std::unique_ptr<Zones> load(const uint8_t* data, size_t size);
    const char* version() const;
    int resolve(int region, bool fixed, int fold, int64_t wall_sec, BaziTime* out) const;

private:
    Zones() = default;
    TzPack pack_;
};

}  // namespace bazi
