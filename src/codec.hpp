#pragma once

#include "business.hpp"
#include "bazi/v1/common.upb.h"
#include "bazi/v1/calendar.upb.h"
#include "bazi/v1/time.upb.h"
#include "bazi/v1/rules.upb.h"
#include "bazi/v1/diagnostic.upb.h"
#include "bazi/v1/ganzhi.upb.h"
#include "bazi/v1/relationship.upb.h"
#include "bazi/v1/shensha.upb.h"
#include "bazi/v1/luck.upb.h"
#include "bazi/v1/chart.upb.h"
#include <new>

namespace bazi::codec {
template<typename T> T* checked(T* value) {
    if (!value) throw std::bad_alloc();
    return value;
}

void chart_result(upb_Arena*, bazi_v1_ChartResult*, const Astronomy&, const Reading&);
void luck_result(upb_Arena*, bazi_v1_LuckResult*, const Astronomy&, const Reading&, const Expansion&);
} // namespace bazi::codec
