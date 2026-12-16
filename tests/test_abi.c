#include "bazi.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(x)                                                                                           \
    do {                                                                                                   \
        if (!(x)) {                                                                                        \
            fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #x);                                        \
            exit(1);                                                                                       \
        }                                                                                                  \
    } while (0)

static void check_timezone(BaziEngine *e) {
    BaziRequestV1 r = {
        .struct_size = sizeof r, .region = BAZI_MAINLAND, .civil = {1990, 6, 15, 12, 0, 0, 0}};
    BaziInstantV1 t = {.struct_size = sizeof t};
    CHECK(bazi_resolve_v1(e, &r, &t) == BAZI_OK);
    CHECK(t.unix_us == INT64_C(645418800000000) && (t.flags & BAZI_DST_APPLIED));
    r.policy = BAZI_FIXED_UTC8;
    CHECK(bazi_resolve_v1(e, &r, &t) == BAZI_OK);
    CHECK(t.unix_us == INT64_C(645422400000000) && t.flags == (BAZI_FIXED | BAZI_DST_WINDOW));
    r.civil = (BaziCivil){1986, 5, 4, 2, 30, 0, 0};
    CHECK(bazi_resolve_v1(e, &r, &t) == BAZI_OK && t.time.count == 1 && (t.flags & BAZI_DST_WINDOW));
    r.policy = BAZI_AUTO;
    CHECK(bazi_resolve_v1(e, &r, &t) == BAZI_GAP && t.time.selected == -1 && t.time.count == 0);
    CHECK(t.time.transition_sec == 515527200 && t.time.offset_sec[0] == 28800 &&
          t.time.offset_sec[1] == 32400);
    r.civil = (BaziCivil){1991, 9, 15, 1, 30, 0, 0};
    CHECK(bazi_resolve_v1(e, &r, &t) == BAZI_FOLD && t.time.count == 2 && t.time.selected == -1);
    CHECK(t.time.unix_sec[0] == 684865800 && t.time.unix_sec[1] == 684869400);
    for (int i = 1; i <= 2; i++) {
        r.fold = i;
        CHECK(bazi_resolve_v1(e, &r, &t) == BAZI_OK && t.time.selected == i - 1);
        CHECK(t.unix_us == t.time.unix_sec[i - 1] * 1000000);
    }
    r.fold = 0;
    for (int region = 1; region <= 4; region++) {
        r.region = region;
        r.civil = (BaziCivil){1900, 1, 1, 0, 0, 0, 0};
        CHECK(bazi_resolve_v1(e, &r, &t) == BAZI_OK && t.time.offset_sec[0] == 28800);
        CHECK((t.flags & BAZI_HISTORICAL_APPROX) && (t.flags & BAZI_HISTORICAL_SCALE));
        r.civil = (BaziCivil){1949, 5, 15, 12, 0, 0, 0};
        CHECK(bazi_resolve_v1(e, &r, &t) == BAZI_OK &&
              t.time.offset_sec[0] == (region == 1 ? 28800 : 32400));
        r.civil = (BaziCivil){1979, 10, 15, 12, 0, 0, 0};
        CHECK(bazi_resolve_v1(e, &r, &t) == BAZI_OK);
        CHECK(t.time.offset_sec[0] == ((region == 2 || region == 3) ? 32400 : 28800));
    }
    r.region = 5;
    CHECK(bazi_resolve_v1(e, &r, &t) == BAZI_INVALID);
}

static void check_chart(BaziEngine *e) {
    BaziRequestV1 r = {
        .struct_size = sizeof r, .region = BAZI_MAINLAND, .civil = {2024, 2, 4, 16, 27, 7, 0}};
    BaziChartV1 c = {.struct_size = sizeof c};
    BaziEvent term, prev, next;
    CHECK(bazi_term_v1(e, 2024, 2, &term) == BAZI_OK);
    CHECK(llabs(term.unix_us - INT64_C(1707035227592518)) < 2000);
    CHECK(bazi_compute_v1(e, &r, &c) == BAZI_OK && c.next_jie.tt_us == term.tt_us);
    CHECK(c.year.stem == 9 && c.year.branch == 3 && c.month.stem == 1 && c.month.branch == 1);
    CHECK(c.until_jie_us > 590000 && c.until_jie_us < 595000);
    r.civil.second = 8;
    CHECK(bazi_compute_v1(e, &r, &c) == BAZI_OK && c.previous_jie.tt_us == term.tt_us);
    CHECK(c.year.stem == 0 && c.year.branch == 4 && c.month.stem == 2 && c.month.branch == 2);
    CHECK(bazi_moons_v1(e, c.instant.tt_us, &prev, &next) == BAZI_OK);
    CHECK(prev.tt_us < c.instant.tt_us && next.tt_us > c.instant.tt_us && prev.term == -1);
    CHECK(bazi_moons_v1(e, next.tt_us, &prev, &next) == BAZI_OK && prev.unix_us < next.unix_us);
    r.precision = BAZI_WHOLE_MINUTE;
    CHECK(bazi_compute_v1(e, &r, &c) == BAZI_INVALID);
    r.civil.second = 0;
    CHECK(bazi_compute_v1(e, &r, &c) == BAZI_OK && (c.flags & BAZI_CROSSES_TERM));
    r.precision = BAZI_EXACT;
    r.civil = (BaziCivil){2000, 1, 1, 23, 0, 0, 0};
    CHECK(bazi_compute_v1(e, &r, &c) == BAZI_OK);
    CHECK(c.day.stem == 4 && c.day.branch == 6 && c.hour.stem == 0 && c.hour.branch == 0);
    r.rollover = BAZI_ZI_START;
    CHECK(bazi_compute_v1(e, &r, &c) == BAZI_OK && (c.flags & BAZI_NEAR_DAY));
    CHECK(c.day.stem == 5 && c.day.branch == 7 && c.hour.stem == 0 && c.hour.branch == 0);
    r.civil = (BaziCivil){2024, 1, 1, 0, 0, 0, 0};
    CHECK(bazi_compute_v1(e, &r, &c) == BAZI_OK && c.day.stem == 0 && c.day.branch == 0);
    r.clock = BAZI_APPARENT_SOLAR;
    CHECK(bazi_compute_v1(e, &r, &c) == BAZI_INVALID);
    r.has_longitude = 1;
    r.longitude_deg = 116.4074;
    CHECK(bazi_compute_v1(e, &r, &c) == BAZI_OK && c.chart_clock.year == 2023);
    CHECK(fabs(c.solar.longitude_sec - 27937.776) < 1e-6 && c.solar.mean.microsecond == 776000);
    CHECK(c.solar.eot_sec < -150 && c.solar.eot_sec > -210);
    r.civil = (BaziCivil){1900, 1, 1, 0, 0, 0, 0};
    CHECK(bazi_compute_v1(e, &r, &c) == BAZI_OK && c.chart_clock.year == 1899);
    r.civil = (BaziCivil){2100, 12, 31, 23, 59, 59, 999999};
    CHECK(bazi_compute_v1(e, &r, &c) == BAZI_OK && (c.flags & BAZI_PREDICTED));
    r.civil.year = 2101;
    CHECK(bazi_compute_v1(e, &r, &c) == BAZI_RANGE);
    r.civil = (BaziCivil){1900, 2, 29, 0, 0, 0, 0};
    CHECK(bazi_compute_v1(e, &r, &c) == BAZI_INVALID);
    r.civil = (BaziCivil){2000, 2, 29, 0, 0, 60, 0};
    CHECK(bazi_compute_v1(e, &r, &c) == BAZI_INVALID);
    BaziSolarV1 solar = {.struct_size = sizeof solar};
    CHECK(bazi_solar_v1(e, INT64_MIN, 120, &solar) == BAZI_RANGE);
    CHECK(bazi_solar_v1(e, 0, NAN, &solar) == BAZI_INVALID);
    CHECK(bazi_solar_v1(e, 0, 120, &solar) == BAZI_OK && solar.mean.hour == 8);
    BaziLunar l;
    CHECK(bazi_lunar_from_day_v1(e, 2033, 12, 22, &l) == BAZI_OK);
    CHECK(l.month == 11 && l.leap == 1 && l.day == 1);
    l.day = 30;
    BaziDate d;
    CHECK(bazi_day_from_lunar_v1(e, &l, &d) == BAZI_INVALID);
}

int main(int argc, char **argv) {
    CHECK(argc == 3 && bazi_abi_version() == BAZI_ABI_VERSION);
    BaziEngine *e = NULL;
    CHECK(bazi_create_v1(NULL, argv[2], &e) == BAZI_INVALID && !e);
    CHECK(bazi_create_v1(argv[1], argv[2], &e) == BAZI_OK && e);
    struct {
        BaziInfoV1 info;
        uint64_t extra;
    } ext = {.extra = 12345};
    CHECK(bazi_info_v1(e, &ext.info) == BAZI_INVALID);
    ext.info.struct_size = sizeof ext;
    CHECK(bazi_info_v1(e, &ext.info) == BAZI_OK && ext.extra == 12345 &&
          ext.info.struct_size == sizeof ext);
    CHECK(ext.info.eot_start_tt_us == INT64_C(-3155932800000000) && ext.info.eot_count == 73420);
    CHECK(ext.info.first_term_year == 1898 && ext.info.last_term_year == 2225 &&
          ext.info.moon_count == 4057);
    check_timezone(e);
    check_chart(e);
    printf("libbazi ABI %u, tzdb %s: C checks passed\n", bazi_abi_version(), ext.info.tzdb);
    bazi_destroy(e);
    bazi_destroy(NULL);
}
