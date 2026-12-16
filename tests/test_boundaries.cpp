#include "bazi.h"

#include <cstdio>
#include <cstdlib>
#include <ctime>

namespace {

char context[96] = "initialization";

#define CHECK(expr)                                                               \
    do {                                                                          \
        if (!(expr)) {                                                            \
            std::fprintf(stderr, "%s:%d: %s: %s failed\n", __FILE__, __LINE__,    \
                         context, #expr);                                         \
            std::exit(EXIT_FAILURE);                                              \
        }                                                                         \
    } while (false)

BaziCivil utc8(int64_t unix_us) {
    // All tested terms are after 1970, so the remainder is nonnegative.
    const std::time_t seconds = static_cast<std::time_t>(unix_us / 1000000 + 8 * 3600);
    std::tm local{};
    CHECK(gmtime_r(&seconds, &local) != nullptr);
    return {local.tm_year + 1900, local.tm_mon + 1, local.tm_mday, local.tm_hour,
            local.tm_min, local.tm_sec, static_cast<int32_t>(unix_us % 1000000)};
}

bool matches(BaziPillar pillar, int cycle) {
    return pillar.stem == cycle % 10 && pillar.branch == cycle % 12;
}

void check_terms(const BaziEngine* engine) {
    BaziRequestV1 request{};
    request.struct_size = sizeof(request);
    request.region = BAZI_MAINLAND;
    request.policy = BAZI_FIXED_UTC8;
    request.precision = BAZI_EXACT;
    request.has_longitude = 1;
    request.longitude_deg = 87.6;  // Shift the solar clock well behind civil time.

    int events = 0;
    for (int year = 1972; year <= 2100; ++year) {
        for (int term = 0; term < 24; ++term) {
            std::snprintf(context, sizeof(context), "year=%d term=%d", year, term);
            BaziEvent event{};
            CHECK(bazi_term_v1(engine, year, term, &event) == BAZI_OK);
            CHECK(event.term == term);
            CHECK(utc8(event.unix_us).year == year);
            ++events;

            for (int delta = -1; delta <= 1; ++delta) {
                std::snprintf(context, sizeof(context), "year=%d term=%d delta=%+d us",
                              year, term, delta);
                request.civil = utc8(event.unix_us + delta);
                request.clock = BAZI_CIVIL;
                BaziChartV1 civil{};
                civil.struct_size = sizeof(civil);
                CHECK(bazi_compute_v1(engine, &request, &civil) == BAZI_OK);
                CHECK(civil.instant.unix_us == event.unix_us + delta);
                CHECK(civil.instant.tt_us == event.tt_us + delta);

                // Lichun 1924 began a Jiazi year and a Bingyin month (cycle 2).
                // Only even terms advance the month; equality belongs to the new month.
                const int before_jie = (term % 2 == 0 && delta < 0) ? 1 : 0;
                const int month_cycle = 12 * (year - 1924) + 1 + term / 2 - before_jie;
                const int year_cycle = (month_cycle - 2) / 12;
                CHECK(matches(civil.year, year_cycle));
                CHECK(matches(civil.month, month_cycle));

                request.clock = BAZI_APPARENT_SOLAR;
                BaziChartV1 solar{};
                solar.struct_size = sizeof(solar);
                CHECK(bazi_compute_v1(engine, &request, &solar) == BAZI_OK);
                CHECK(solar.instant.unix_us == civil.instant.unix_us);
                CHECK(solar.chart_clock.hour != civil.chart_clock.hour);
                CHECK(matches(solar.year, year_cycle));
                CHECK(matches(solar.month, month_cycle));
            }
        }
    }
    CHECK(events == 3096);
}

void check_lunar_round_trips(const BaziEngine* engine) {
    constexpr int lengths[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    int days = 0;
    for (int year = 1900; year <= 2100; ++year) {
        const bool leap = year % 4 == 0 && (year % 100 != 0 || year % 400 == 0);
        for (int month = 1; month <= 12; ++month) {
            const int last = lengths[month - 1] + (month == 2 && leap);
            for (int day = 1; day <= last; ++day) {
                std::snprintf(context, sizeof(context), "%04d-%02d-%02d", year, month, day);
                BaziLunar lunar{};
                CHECK(bazi_lunar_from_day_v1(engine, year, month, day, &lunar) == BAZI_OK);
                BaziDate back{};
                CHECK(bazi_day_from_lunar_v1(engine, &lunar, &back) == BAZI_OK);
                CHECK(back.year == year && back.month == month && back.day == day);
                ++days;
            }
        }
    }
    CHECK(days == 73414);
}

}  // namespace

int main(int argc, char** argv) {
    CHECK(argc == 3);
    BaziEngine* engine = nullptr;
    CHECK(bazi_create_v1(argv[1], argv[2], &engine) == BAZI_OK);
    CHECK(engine != nullptr);
    check_terms(engine);
    check_lunar_round_trips(engine);
    bazi_destroy(engine);
    std::puts("Passed: 3096 terms at -1/0/+1 us on both clocks, 73414 lunar round trips");
    return EXIT_SUCCESS;
}
