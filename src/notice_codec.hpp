#pragma once

#include "codec.hpp"
#include <initializer_list>

namespace bazi::codec {

// Both operations use the same native clock and the already serialized boundary
// list. Indices must also count events that don't produce a pillar notice.
template<class Add>
void write_notices(upb_Arena* a, const Reading& r, const bazi_v1_Diagnostics* diag, Add add) {
    const auto emit = [&](int code, int severity, int slot, std::initializer_list<int> actions) {
        auto* n = checked(add());
        bazi_v1_Notice_set_code(n, code);
        bazi_v1_Notice_set_severity(n, severity);
        if (slot && !bazi_v1_Notice_add_affected_pillars(n, slot, a)) throw std::bad_alloc();
        for (int action : actions)
            if (!bazi_v1_Notice_add_actions(n, action, a)) throw std::bad_alloc();
        return n;
    };
    const auto& clock = r.chart.chart_clock;
    const auto& civil = r.request.civil;
    if (clock.hour == 23)
        emit(bazi_v1_NOTICE_CODE_DAY_ROLLOVER_DIFFERENCE, bazi_v1_NOTICE_SEVERITY_INFO,
             bazi_v1_ENTITY_SLOT_DAY, {bazi_v1_NOTICE_ACTION_COMPARE_DAY_ROLLOVER,
                                       bazi_v1_NOTICE_ACTION_CHANGE_DAY_ROLLOVER});

    struct BoundaryNotice { int type, slot, near_code, crosses_code; };
    static constexpr BoundaryNotice kinds[] = {
        {bazi_v1_BOUNDARY_TYPE_DAY, bazi_v1_ENTITY_SLOT_DAY,
         bazi_v1_NOTICE_CODE_NEAR_DAY_BOUNDARY, bazi_v1_NOTICE_CODE_CROSSES_DAY_BOUNDARY},
        {bazi_v1_BOUNDARY_TYPE_HOUR, bazi_v1_ENTITY_SLOT_HOUR,
         bazi_v1_NOTICE_CODE_NEAR_HOUR_BOUNDARY, bazi_v1_NOTICE_CODE_CROSSES_HOUR_BOUNDARY},
        {bazi_v1_BOUNDARY_TYPE_YEAR, bazi_v1_ENTITY_SLOT_YEAR,
         bazi_v1_NOTICE_CODE_NEAR_YEAR_BOUNDARY, bazi_v1_NOTICE_CODE_CROSSES_YEAR_BOUNDARY},
        {bazi_v1_BOUNDARY_TYPE_MONTH, bazi_v1_ENTITY_SLOT_MONTH,
         bazi_v1_NOTICE_CODE_NEAR_MONTH_BOUNDARY, bazi_v1_NOTICE_CODE_CROSSES_MONTH_BOUNDARY},
    };
    size_t count = 0;
    const auto* events = bazi_v1_Diagnostics_boundaries(diag, &count);
    for (size_t i = 0; i < count; ++i) {
        for (const auto& k : kinds) {
            if (bazi_v1_Boundary_type(events[i]) != k.type) continue;
            const bool crosses = bazi_v1_Boundary_crosses(events[i]);
            auto* n = emit(crosses ? k.crosses_code : k.near_code,
                           crosses ? bazi_v1_NOTICE_SEVERITY_UNCERTAIN : bazi_v1_NOTICE_SEVERITY_CAUTION,
                           k.slot, {crosses ? bazi_v1_NOTICE_ACTION_PROVIDE_SECONDS : bazi_v1_NOTICE_ACTION_CHECK_BIRTH_TIME,
                                    bazi_v1_NOTICE_ACTION_VIEW_BOUNDARY});
            bazi_v1_Notice_set_boundary_index(n, i);
        }
    }

    const bool date_changed = record_date(clock) != record_date(civil);
    const bool day_changed = pillar_dates(clock, r.request.rollover).day != pillar_dates(civil, r.request.rollover).day;
    if (date_changed)
        emit(bazi_v1_NOTICE_CODE_CLOCK_DATE_CHANGED, bazi_v1_NOTICE_SEVERITY_INFO,
             day_changed ? bazi_v1_ENTITY_SLOT_DAY : 0, {bazi_v1_NOTICE_ACTION_VIEW_TIME_CORRECTION});
    if (chart_hour_branch(clock) != chart_hour_branch(civil)) {
        auto* n = emit(bazi_v1_NOTICE_CODE_CLOCK_HOUR_CHANGED, bazi_v1_NOTICE_SEVERITY_INFO,
                       bazi_v1_ENTITY_SLOT_HOUR, {bazi_v1_NOTICE_ACTION_VIEW_TIME_CORRECTION});
        // Crossing 23:00 can change the day pillar without changing the calendar date.
        if (day_changed && !date_changed && !bazi_v1_Notice_add_affected_pillars(n, bazi_v1_ENTITY_SLOT_DAY, a))
            throw std::bad_alloc();
    }
    if (r.chart.flags & BAZI_DST_APPLIED)
        emit(bazi_v1_NOTICE_CODE_DST_ADJUSTED, bazi_v1_NOTICE_SEVERITY_INFO, 0,
             {bazi_v1_NOTICE_ACTION_VIEW_TIME_CORRECTION});
    if (r.chart.flags & BAZI_HISTORICAL_APPROX)
        emit(bazi_v1_NOTICE_CODE_HISTORICAL_TIME_APPROX, bazi_v1_NOTICE_SEVERITY_CAUTION, 0,
             {bazi_v1_NOTICE_ACTION_CHECK_BIRTH_TIME});
}

} // namespace bazi::codec
