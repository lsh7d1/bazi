#include "luck.hpp"
#include "civil.hpp"

#include <climits>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <iterator>

using namespace bazi;

namespace {
void check(bool ok, int line) {
    if (!ok) {
        std::cerr << "luck check failed at line " << line << '\n';
        std::exit(1);
    }
}
#define CHECK(expr) check((expr), __LINE__)

int64_t noon(const Astronomy& sky, int y, int m, int d) {
    const auto unix_us = (cctz::civil_second(y, m, d, 4) - epoch_sec) * second_us;
    return sky.scale.to_tt(unix_us + 123456);
}

void conversion(const Astronomy& sky) {
    // Controlled jie distances isolate calendar arithmetic from ephemeris values.
    BaziChartV1 chart{};
    auto& birth = chart.instant.tt_us;
    birth = noon(sky, 2024, 1, 31);
    chart.next_jie.tt_us = birth + day_us / 4;
    chart.previous_jie.tt_us = birth - 3 * day_us;
    LuckStart s{};
    CHECK(luck_start(sky, chart, 1, 1, 1, s));
    CHECK(s.direction == 1 && s.months == 1 && s.tt_us == noon(sky, 2024, 2, 29));
    CHECK(luck_start(sky, chart, 2, 1, 1, s));
    CHECK(s.direction == 2 && s.years == 1 && s.tt_us == noon(sky, 2025, 1, 31));
    chart.year.stem = 9;
    CHECK(luck_start(sky, chart, 1, 1, 2, s));
    CHECK(s.direction == 2 && s.tt_us == birth + 31'556'926'080'000LL);
    CHECK(s.years == 0 && s.months == 11 && s.days == 30);
    CHECK(s.hours == 5 && s.minutes == 48 && s.seconds == 46);
    CHECK(luck_start(sky, chart, 2, 1, 1, s) && s.direction == 1);
    CHECK(!luck_start(sky, chart, 0, 1, 1, s));
    CHECK(!luck_start(sky, chart, 3, 2, 1, s));
    CHECK(!luck_start(sky, chart, 1, 0, 1, s));
    CHECK(!luck_start(sky, chart, 1, 1, 3, s));

    birth = noon(sky, 2024, 2, 29);
    chart.next_jie.tt_us = birth + 3 * day_us;
    CHECK(luck_start(sky, chart, 0, 2, 1, s) && s.tt_us == noon(sky, 2025, 2, 28));
    chart.next_jie.tt_us += day_us / 4;
    CHECK(luck_start(sky, chart, 0, 2, 1, s) && s.tt_us == noon(sky, 2025, 3, 29));
    chart.previous_jie.tt_us = birth - 7200 * second_us - 31'525'001;
    CHECK(luck_start(sky, chart, 0, 3, 1, s));
    CHECK(s.days == 10 && s.hours == 1 && s.minutes == 3 && s.seconds == 3);
    CHECK(s.tt_us == birth + 10 * day_us + 3783 * second_us + 120);
    chart.previous_jie.tt_us = birth;
    CHECK(luck_start(sky, chart, 0, 3, 1, s) && s.tt_us == birth);
    chart.month = {0, 0};
    Period p{};
    CHECK(period(sky, chart, s, 5, 1, 0, p));
    CHECK(p.pillar.stem == 9 && p.pillar.branch == 11 && p.index == 1);
    CHECK(p.begin == birth && p.end == noon(sky, 2034, 2, 28));
    const auto end = p.end;
    CHECK(period(sky, chart, s, 5, 2, 0, p));
    CHECK(p.begin == end && p.end == noon(sky, 2044, 2, 29));
    CHECK(period(sky, chart, s, 5, 20, 0, p));
    CHECK(p.begin == noon(sky, 2214, 2, 28) && p.end == noon(sky, 2224, 2, 29));
    CHECK(!period(sky, chart, s, 5, 21, 0, p));
    --s.tt_us;
    CHECK(!period(sky, chart, s, 5, 1, 0, p));
}

void boundaries(const Astronomy& sky) {
    BaziChartV1 chart{};
    const int i = (2024 - Astronomy::first_year) * 24 + 2;
    const auto spring = sky.terms[i];
    chart.instant.tt_us = spring - 1;
    chart.next_jie.tt_us = spring;
    chart.hour = {9, 11};
    LuckStart s{};
    CHECK(luck_start(sky, chart, 0, 2, 1, s) && s.tt_us == spring + 119);
    CHECK(luck_start(sky, chart, 0, 2, 2, s) && s.tt_us == spring + 121);
    Period p{};
    CHECK(period(sky, chart, s, 6, 1, 0, p));
    CHECK(p.begin == spring - 1 && p.end == spring && p.year == 2023);
    CHECK(p.pillar.stem == 0 && p.pillar.branch == 0);
    CHECK(period(sky, chart, s, 6, 2, 0, p) && p.begin == spring && p.year == 2024);
    CHECK(period(sky, chart, {}, 8, 2023, 1, p) && p.end < spring - 1);
    CHECK(period(sky, chart, {}, 8, 2023, 12, p) && p.end == spring);
    chart.instant.tt_us = spring;
    chart.previous_jie.tt_us = spring;
    chart.next_jie.tt_us = sky.terms[i + 2];
    CHECK(luck_start(sky, chart, 0, 2, 1, s) && s.years >= 9);
    CHECK(luck_start(sky, chart, 0, 3, 1, s) && s.tt_us == spring);
    CHECK(period(sky, chart, s, 6, 1, 0, p) && p.end == sky.terms[i + 24]);
    CHECK(p.pillar.stem == 8 && p.pillar.branch == 10);
    CHECK(!period(sky, chart, {}, 7, 2023, 0, p));
    CHECK(period(sky, chart, {}, 7, 2024, 0, p) && p.begin == spring);
    CHECK(p.pillar.stem == 0 && p.pillar.branch == 4);
    CHECK(period(sky, chart, {}, 8, 2024, 1, p) && p.begin == spring);
    CHECK(p.pillar.stem == 2 && p.pillar.branch == 2 && p.end == sky.terms[i + 2]);
    for (int slot = 5; slot <= 8; ++slot) {
        for (int bad : {INT_MIN, 0, INT_MAX}) CHECK(!period(sky, chart, s, slot, bad, 0, p));
    }
    CHECK(!period(sky, chart, {}, 6, 1, 0, p));
    CHECK(!period(sky, chart, {}, 7, 2221, 0, p));
    CHECK(!period(sky, chart, {}, 8, 2024, 13, p));
    CHECK(!period(sky, chart, {}, 8, 2024, 0, p));
    CHECK(!period(sky, chart, {}, 7, 2024, 1, p));
    CHECK(!period(sky, chart, {}, 9, 2024, 0, p));
}

void range(const Astronomy& sky) {
    BaziChartV1 chart{};
    chart.instant.tt_us = noon(sky, 1900, 1, 1);
    Period year{}, month{};
    for (int y = 1899; y <= 2220; ++y) {
        CHECK(period(sky, chart, {}, 7, y, 0, year));
        auto begin = year.begin;
        for (int m = 1; m <= 12; ++m) {
            CHECK(period(sky, chart, {}, 8, y, m, month));
            CHECK(month.begin == begin && month.end > begin);
            CHECK(month.year == y && month.month == m && month.index == 0);
            CHECK(month.pillar.branch == (m + 1) % 12);
            CHECK(month.pillar.stem == (2 * year.pillar.stem + m + 1) % 10);
            begin = month.end;
        }
        CHECK(begin == year.end);
    }
    for (int y : {1900, 2100}) {
        chart.instant.tt_us = noon(sky, y, 12, 31);
        LuckStart s{};
        s.direction = 1;
        s.tt_us = chart.instant.tt_us;
        CHECK(period(sky, chart, s, 5, (2220 - y) / 10, 0, month));
        CHECK(month.end == noon(sky, 2220, 12, 31));
        CHECK(period(sky, chart, s, 6, 2221 - y, 0, month) && month.end == year.end);
        CHECK(!period(sky, chart, s, 6, 2222 - y, 0, month));
    }
}
} // namespace

int main(int argc, char** argv) {
    CHECK(argc == 2);
    std::ifstream input(argv[1], std::ios::binary);
    std::vector<uint8_t> data(std::istreambuf_iterator<char>(input), {});
    Astronomy sky;
    CHECK(sky.load(data.data(), data.size()));
    conversion(sky);
    boundaries(sky);
    range(sky);
}
