#pragma once

#include "chart.hpp"
#include "bazi/v1/diagnostic.upb.h"
#include "bazi/v1/time.upb.h"

namespace bazi::codec {

int read_time(const bazi_v1_ChartInput* input, const BaziEngine& engine, BaziRequestV1& req, int& sex);
void write_time(upb_Arena*, bazi_v1_ChartTime*, const BaziRequestV1&, int sex, const BaziChartV1&);
void write_day_decision(upb_Arena*, bazi_v1_DayDecision*, int rollover, const BaziChartV1&);
void write_diagnostics(upb_Arena*, bazi_v1_Diagnostics*, const BaziEngine&, const BaziRequestV1&,
                       const BaziChartV1&, BaziStatus);
void write_instant(bazi_v1_Instant*, int64_t tt_us, int64_t unix_us, uint32_t flags);

} // namespace bazi::codec
