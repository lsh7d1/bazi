#pragma once

#include "astronomy.hpp"
#include "zone.hpp"

struct BaziEngine {
    std::unique_ptr<bazi::Zones> zones;
    bazi::Astronomy sky;

    BaziStatus resolve(const BaziRequestV1& input, BaziInstantV1& result) const;
    BaziStatus compute(const BaziRequestV1& input, BaziChartV1& result) const;
};
