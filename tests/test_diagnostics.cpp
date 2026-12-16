#include "diagnostics.hpp"
#include "civil.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>

using namespace bazi;

#define CHECK(expr) do { if (!(expr)) { \
    std::fprintf(stderr, "line %d: %s\n", __LINE__, #expr); std::exit(1); \
} } while (false)

namespace {

std::vector<uint8_t> load(const char* path) {
    std::ifstream input(path, std::ios::binary);
    CHECK(input.good());
    return {std::istreambuf_iterator<char>(input), {}};
}

Boundary find(const std::vector<Boundary>& events, int type) {
    const auto it = std::find_if(events.begin(), events.end(),
                                 [=](const Boundary& e) { return e.type == type; });
    CHECK(it != events.end());
    return *it;
}

} // namespace

int main(int argc, char** argv) {
    CHECK(argc == 3);
    BaziEngine engine;
    const auto tz = load(argv[1]), astro = load(argv[2]);
    engine.zones = Zones::load(tz.data(), tz.size());
    CHECK(engine.zones && engine.sky.load(astro.data(), astro.size()));
    BaziRequestV1 req{};
    req.struct_size = sizeof(req);
    req.region = BAZI_MAINLAND;
    const auto run = [&](BaziCivil civil) {
        req.civil = civil;
        BaziChartV1 chart{};
        CHECK(engine.compute(req, chart) == BAZI_OK);
        auto events = boundaries(engine, req, chart);
        for (const auto& e : events) {
            CHECK(e.distance_us == e.tt_us - chart.instant.tt_us);
            CHECK(e.term == -1 || e.type <= 3);
            CHECK(!e.crosses || req.precision == BAZI_WHOLE_MINUTE);
        }
        return events;
    };

    constexpr auto minute = 60 * second_us;
    for (int i = 0; i < 24; ++i) {
        const auto tt = engine.sky.terms[(2024 - Astronomy::first_year) * 24 + i];
        const auto wall = engine.sky.scale.to_unix(tt) + beijing_us;
        const int type = i % 2 ? 3 : 2;
        const auto exact = find(run(clock_at(wall)), type);
        CHECK(exact.term == i && exact.tt_us == tt && !exact.crosses && exact.distance_us == 0);
        CHECK(find(run(clock_at(wall - minute)), type).distance_us == minute);
        CHECK(find(run(clock_at(wall + minute)), type).distance_us == -minute);
        req.precision = BAZI_WHOLE_MINUTE;
        const auto events = run(clock_at(wall - mod(wall, minute)));
        CHECK(find(events, type).crosses && find(events, type).distance_us == mod(wall, minute));
        if (i == 2) CHECK(find(events, 1).crosses && find(events, 1).tt_us == tt);
        req.precision = BAZI_EXACT;
    }

    req.precision = BAZI_WHOLE_MINUTE;
    auto events = run({2024, 2, 9, 23, 59, 0, 0});
    CHECK(events.size() == 2 && find(events, 4).distance_us == minute);
    CHECK(!find(events, 6).crosses && find(events, 6).distance_us == minute);
    events = run({2024, 2, 10, 0, 0, 0, 0});
    CHECK(!find(events, 4).crosses && find(events, 6).distance_us == 0);
    req.rollover = BAZI_ZI_START;
    CHECK(run({2024, 2, 10, 0, 0, 0, 0}).size() == 1);
    req.has_longitude = 1;
    req.clock = BAZI_MEAN_SOLAR;
    req.longitude_deg = 120.125;
    events = run({2024, 2, 9, 22, 59, 0, 0});
    CHECK(find(events, 4).crosses && find(events, 5).crosses);
    CHECK(find(events, 4).distance_us == 30 * second_us);
    events = run({2024, 2, 9, 23, 0, 0, 0});
    CHECK(!find(events, 5).crosses && find(events, 5).distance_us == -30 * second_us);
    req.clock = BAZI_APPARENT_SOLAR;
    const auto solar = find(run({2024, 2, 9, 23, 13, 0, 0}), 4);
    CHECK(solar.crosses);
    BaziSolarV1 before{}, after{};
    CHECK(engine.sky.solar(solar.unix_us - 1, req.longitude_deg, before));
    CHECK(engine.sky.solar(solar.unix_us, req.longitude_deg, after));
    CHECK(before.apparent.hour == 22 && after.apparent.hour == 23);
    req.precision = BAZI_EXACT;
    CHECK(run(clock_at(solar.unix_us - minute - 1 + beijing_us)).empty());
    CHECK(find(run(clock_at(solar.unix_us - minute + beijing_us)), 5).distance_us == minute);

    req.clock = BAZI_CIVIL;
    events = run({1986, 5, 4, 1, 59, 59, 999999});
    CHECK(find(events, 7).distance_us == 1 && find(events, 5).distance_us == 1);
    CHECK(find(run({1986, 5, 4, 3, 0, 1, 0}), 7).distance_us == -second_us);
    req.policy = BAZI_FIXED_UTC8;
    CHECK(run({1986, 5, 4, 1, 59, 59, 999999}).empty());
    req.policy = BAZI_AUTO;
    req.fold = BAZI_EARLIER;
    CHECK(find(run({1991, 9, 15, 1, 59, 59, 0}), 7).distance_us == second_us);
    req.fold = BAZI_LATER;
    CHECK(run({1991, 9, 15, 1, 59, 59, 0}).empty());
    events = run({1991, 9, 15, 1, 0, 0, 0});
    CHECK(events.size() == 1 && find(events, 7).distance_us == 0);
    req.rollover = BAZI_MIDNIGHT;
    const auto historical = find(run({1900, 1, 1, 0, 0, 21, 0}), 4);
    CHECK(historical.unix_us == (epoch_day - cctz::civil_day(1900, 1, 1)) * -day_us - beijing_us);
    CHECK(historical.tt_us == engine.sky.scale.to_tt(historical.unix_us));
}
