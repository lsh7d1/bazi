#include "time_codec.hpp"
#include "bazi/v1/calendar.upb.h"
#include "civil.hpp"
#include "diagnostics.hpp"
#include "traits.hpp"

#include <cmath>
#include <new>

namespace bazi::codec {
namespace {

template<class T> T* checked(T* ptr) {
    if (!ptr) throw std::bad_alloc();
    return ptr;
}

int read_date(const bazi_v1_ChartInput* input, const Lunar& calendar, BaziCivil& civil) {
    if (const auto* solar = bazi_v1_ChartInput_solar(input)) {
        civil.year = bazi_v1_Date_year(solar);
        civil.month = bazi_v1_Date_month(solar);
        civil.day = bazi_v1_Date_day(solar);
    } else if (const auto* lunar = bazi_v1_ChartInput_lunar(input)) {
        const BaziLunar date{bazi_v1_LunarDate_year(lunar), bazi_v1_LunarDate_month(lunar),
                             bazi_v1_LunarDate_day(lunar), bazi_v1_LunarDate_leap(lunar)};
        if (date.year < 1899 || date.year > 2100) return bazi_v1_ERROR_CODE_RANGE;
        int32_t day;
        if (!calendar.to_day(date, &day)) return bazi_v1_ERROR_CODE_INPUT;
        // Keep the Gregorian date as a local record label until zone resolution.
        const auto local = epoch_day + day;
        civil.year = static_cast<int32_t>(local.year());
        civil.month = local.month();
        civil.day = local.day();
    } else {
        return bazi_v1_ERROR_CODE_INPUT;
    }
    if (civil.year < 1900 || civil.year > 2100) return bazi_v1_ERROR_CODE_RANGE;
    return valid_date(civil.year, civil.month, civil.day) ? 0 : bazi_v1_ERROR_CODE_INPUT;
}

void write_date(bazi_v1_Date* out, cctz::civil_day date) {
    bazi_v1_Date_set_year(out, static_cast<int32_t>(date.year()));
    bazi_v1_Date_set_month(out, date.month());
    bazi_v1_Date_set_day(out, date.day());
}

void write_correction(bazi_v1_TimeCorrection* out, const BaziRequestV1& req, const BaziChartV1& chart) {
    const auto& time = chart.instant.time;
    const auto offset = time.offset_sec[time.selected];
    bazi_v1_TimeCorrection_set_utc_offset_sec(out, offset);
    bazi_v1_TimeCorrection_set_date_offset_days(out, record_date(chart.chart_clock) - record_date(req.civil));
    if (req.clock == BAZI_CIVIL) return;
    double total = chart.solar.longitude_sec - offset;
    bazi_v1_TimeCorrection_set_longitude_correction_sec(out, total);
    if (req.clock == BAZI_APPARENT_SOLAR) {
        bazi_v1_TimeCorrection_set_eot_sec(out, chart.solar.eot_sec);
        total += chart.solar.eot_sec;
    }
    bazi_v1_TimeCorrection_set_total_correction_sec(out, total);
}

void write_civil(upb_Arena* arena, bazi_v1_CivilTime* out, const BaziCivil& c) {
    write_date(checked(bazi_v1_CivilTime_mutable_date(out, arena)), record_date(c));
    bazi_v1_CivilTime_set_hour(out, c.hour);
    bazi_v1_CivilTime_set_minute(out, c.minute);
    bazi_v1_CivilTime_set_second(out, c.second);
    bazi_v1_CivilTime_set_microsecond(out, c.microsecond);
}

void write_term(upb_Arena* arena, bazi_v1_TermEvent* out, const BaziEvent& e) {
    bazi_v1_TermEvent_set_term(out, e.term + 1);
    write_instant(checked(bazi_v1_TermEvent_mutable_instant(out, arena)), e.tt_us, e.unix_us, e.flags);
}

void write_resolution(upb_Arena* arena, bazi_v1_TimeResolution* out, const BaziTime& time, int us) {
    for (int i = 0; i < time.count; ++i) {
        auto* candidate = checked(bazi_v1_TimeResolution_add_candidates(out, arena));
        bazi_v1_TimeCandidate_set_unix_us(candidate, time.unix_sec[i] * second_us + us);
        bazi_v1_TimeCandidate_set_offset_sec(candidate, time.offset_sec[i]);
        bazi_v1_TimeCandidate_set_is_dst(candidate, time.is_dst[i]);
    }
    if (time.selected >= 0 && time.selected < time.count)
        bazi_v1_TimeResolution_set_selected(out, time.selected);
    if (time.flags & (BAZI_SKIPPED | BAZI_REPEATED)) {
        bazi_v1_TimeResolution_set_transition_unix_sec(out, time.transition_sec);
        bazi_v1_TimeResolution_set_before_offset_sec(out, time.offset_sec[0]);
        bazi_v1_TimeResolution_set_after_offset_sec(out, time.offset_sec[1]);
    }
}

} // namespace

int read_time(const bazi_v1_ChartInput* input, const BaziEngine& engine, BaziRequestV1& req, int& sex) {
    if (!input || !bazi_v1_ChartInput_has_hour(input) || !bazi_v1_ChartInput_has_minute(input))
        return bazi_v1_ERROR_CODE_INPUT;
    const int region = bazi_v1_ChartInput_region(input);
    const int precision = bazi_v1_ChartInput_precision(input);
    const int policy = bazi_v1_ChartInput_policy(input);
    const int fold = bazi_v1_ChartInput_fold(input);
    const int clock = bazi_v1_ChartInput_clock(input);
    const int gender = bazi_v1_ChartInput_sex(input);
    if (region < bazi_v1_REGION_MAINLAND || region > bazi_v1_REGION_TAIWAN ||
        precision < bazi_v1_TIME_PRECISION_EXACT_SECOND || precision > bazi_v1_TIME_PRECISION_MINUTE ||
        policy < 0 || policy > bazi_v1_TIME_POLICY_FIXED_UTC8 ||
        fold < 0 || fold > bazi_v1_FOLD_CHOICE_LATER ||
        clock < 0 || clock > bazi_v1_CHART_CLOCK_APPARENT_SOLAR ||
        gender < 0 || gender > bazi_v1_SEX_FEMALE) return bazi_v1_ERROR_CODE_INPUT;

    BaziRequestV1 parsed{};
    parsed.struct_size = sizeof(parsed);
    parsed.rollover = req.rollover;
    parsed.region = region;
    parsed.precision = precision - 1;
    parsed.policy = policy ? policy - 1 : BAZI_AUTO;
    parsed.fold = fold ? fold - 1 : BAZI_REJECT;
    parsed.clock = clock ? clock - 1 : BAZI_CIVIL;
    auto& c = parsed.civil;
    c.hour = bazi_v1_ChartInput_hour(input);
    c.minute = bazi_v1_ChartInput_minute(input);
    c.second = bazi_v1_ChartInput_second(input);
    c.microsecond = bazi_v1_ChartInput_microsecond(input);
    if (c.hour < 0 || c.hour > 23 || c.minute < 0 || c.minute > 59 ||
        c.second < 0 || c.second > 59 || c.microsecond < 0 || c.microsecond >= second_us ||
        (parsed.precision == BAZI_EXACT && !bazi_v1_ChartInput_has_second(input)) ||
        (parsed.precision == BAZI_WHOLE_MINUTE && (c.second || c.microsecond)))
        return bazi_v1_ERROR_CODE_INPUT;
    if (const int error = read_date(input, engine.sky.lunar, c)) return error;
    parsed.has_longitude = bazi_v1_ChartInput_has_longitude_deg(input);
    parsed.longitude_deg = bazi_v1_ChartInput_longitude_deg(input);
    if (!parsed.has_longitude && parsed.clock != BAZI_CIVIL) return bazi_v1_ERROR_CODE_LONGITUDE;
    if (!std::isfinite(parsed.longitude_deg) || std::abs(parsed.longitude_deg) > 180)
        return bazi_v1_ERROR_CODE_INPUT;
    req = parsed;
    sex = gender;
    return 0;
}

void write_instant(bazi_v1_Instant* out, int64_t tt_us, int64_t unix_us, uint32_t flags) {
    bazi_v1_Instant_set_tt_us(out, tt_us);
    bazi_v1_Instant_set_unix_us(out, unix_us);
    bazi_v1_Instant_set_flags(out, flags);
}

void write_day_decision(upb_Arena* a, bazi_v1_DayDecision* out, int rollover, const BaziChartV1& chart) {
    const auto& clock = chart.chart_clock;
    const auto dates = pillar_dates(clock, rollover);
    write_date(checked(bazi_v1_DayDecision_mutable_day_date(out, a)), dates.day);
    write_date(checked(bazi_v1_DayDecision_mutable_hour_stem_date(out, a)), dates.hour_stem);
    if (clock.hour != 23) return;
    bazi_v1_DayDecision_set_is_late_zi(out, true);
    const int other = rollover == BAZI_MIDNIGHT ? BAZI_ZI_START : BAZI_MIDNIGHT;
    const auto day = pillar_dates(clock, other).day;
    auto* alt = checked(bazi_v1_DayDecision_mutable_alternative(out, a));
    bazi_v1_DayAlternative_set_day_rollover(alt, other + 1);
    write_date(checked(bazi_v1_DayAlternative_mutable_day_date(alt, a)), day);
    bazi_v1_DayAlternative_set_day_cycle(alt, mod(day_index(day), 60) + 1);
    bazi_v1_DayAlternative_set_hour_cycle(alt, sexagenary(chart.hour) + 1);
}

void write_time(upb_Arena* arena, bazi_v1_ChartTime* out, const BaziRequestV1& req, int sex,
                const BaziChartV1& chart) {
    write_correction(checked(bazi_v1_ChartTime_mutable_correction(out, arena)), req, chart);
    write_day_decision(arena, checked(bazi_v1_ChartTime_mutable_day_decision(out, arena)), req.rollover, chart);
    write_civil(arena, checked(bazi_v1_ChartTime_mutable_civil(out, arena)), req.civil);
    const auto& birth = chart.instant;
    write_instant(checked(bazi_v1_ChartTime_mutable_birth(out, arena)), birth.tt_us, birth.unix_us, birth.flags);
    write_civil(arena, checked(bazi_v1_ChartTime_mutable_chart_clock(out, arena)), chart.chart_clock);
    auto* lunar = checked(bazi_v1_ChartTime_mutable_lunar(out, arena));
    bazi_v1_LunarDate_set_year(lunar, chart.lunar.year);
    bazi_v1_LunarDate_set_month(lunar, chart.lunar.month);
    bazi_v1_LunarDate_set_day(lunar, chart.lunar.day);
    bazi_v1_LunarDate_set_leap(lunar, chart.lunar.leap);
    if (chart.solar.struct_size) {
        auto* solar = checked(bazi_v1_ChartTime_mutable_solar(out, arena));
        bazi_v1_SolarTime_set_longitude_sec(solar, chart.solar.longitude_sec);
        bazi_v1_SolarTime_set_eot_sec(solar, chart.solar.eot_sec);
        write_civil(arena, checked(bazi_v1_SolarTime_mutable_mean(solar, arena)), chart.solar.mean);
        write_civil(arena, checked(bazi_v1_SolarTime_mutable_apparent(solar, arena)), chart.solar.apparent);
    }
    write_term(arena, checked(bazi_v1_ChartTime_mutable_previous_jie(out, arena)), chart.previous_jie);
    write_term(arena, checked(bazi_v1_ChartTime_mutable_next_jie(out, arena)), chart.next_jie);
    bazi_v1_ChartTime_set_since_jie_us(out, chart.since_jie_us);
    bazi_v1_ChartTime_set_until_jie_us(out, chart.until_jie_us);
    bazi_v1_ChartTime_set_policy(out, req.policy + 1);
    bazi_v1_ChartTime_set_clock(out, req.clock + 1);
    bazi_v1_ChartTime_set_precision(out, req.precision + 1);
    bazi_v1_ChartTime_set_region(out, req.region);
    bazi_v1_ChartTime_set_fold(out, req.fold + 1);
    bazi_v1_ChartTime_set_sex(out, sex);
}

void write_diagnostics(upb_Arena* arena, bazi_v1_Diagnostics* out, const BaziEngine& engine,
                       const BaziRequestV1& req, const BaziChartV1& chart, BaziStatus status) {
    write_resolution(arena, checked(bazi_v1_Diagnostics_mutable_resolution(out, arena)),
                     chart.instant.time, req.civil.microsecond);
    uint64_t flags = chart.flags & 0xfffu;
    if (status == BAZI_OK) {
        BaziCivil last{};
        const bool minute = req.precision == BAZI_WHOLE_MINUTE;
        const auto events = boundaries(engine, req, chart, minute ? &last : nullptr);
        if (minute) {
            auto* range = checked(bazi_v1_Diagnostics_mutable_clock_range(out, arena));
            write_civil(arena, checked(bazi_v1_ClockRange_mutable_start(range, arena)), chart.chart_clock);
            write_civil(arena, checked(bazi_v1_ClockRange_mutable_end_inclusive(range, arena)), last);
        }
        for (const auto& e : events) {
            auto* event = checked(bazi_v1_Diagnostics_add_boundaries(out, arena));
            bazi_v1_Boundary_set_type(event, e.type);
            write_instant(checked(bazi_v1_Boundary_mutable_instant(event, arena)), e.tt_us,
                          e.unix_us, engine.sky.flags(e.unix_us));
            bazi_v1_Boundary_set_distance_us(event, e.distance_us);
            bazi_v1_Boundary_set_crosses(event, e.crosses);
            bazi_v1_Boundary_set_term(event, e.term + 1);
            if (std::abs(e.distance_us) <= 60 * second_us) flags |= uint64_t{1} << (15 + e.type);
            if (e.crosses) flags |= uint64_t{1} << (23 + e.type);
        }
    }
    bazi_v1_Diagnostics_set_flags(out, flags);
}

} // namespace bazi::codec
