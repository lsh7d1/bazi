#include "traits.hpp"

#include <cstdlib>
#include <iostream>

namespace {
using namespace bazi;

void check(bool ok, int line) {
    if (!ok) {
        std::cerr << "traits check failed at line " << line << '\n';
        std::exit(1);
    }
}
#define CHECK(expr) check((expr), __LINE__)

void check_traits() {
    constexpr int elements[] = {0, 0, 1, 1, 2, 2, 3, 3, 4, 4};
    constexpr int gods[][10] = {
        {0,1,2,3,4,5,6,7,8,9}, {1,0,3,2,5,4,7,6,9,8},
        {8,9,0,1,2,3,4,5,6,7}, {9,8,1,0,3,2,5,4,7,6},
        {6,7,8,9,0,1,2,3,4,5}, {7,6,9,8,1,0,3,2,5,4},
        {4,5,6,7,8,9,0,1,2,3}, {5,4,7,6,9,8,1,0,3,2},
        {2,3,4,5,6,7,8,9,0,1}, {3,2,5,4,7,6,9,8,1,0},
    };
    for (int i = 0; i < 10; ++i) {
        CHECK(stem_element(i) == elements[i]);
        for (int j = 0; j < 10; ++j) CHECK(ten_god(i, j) == gods[i][j]);
    }
    constexpr const char* orders[][12] = {
        {"9", "597", "024", "1", "419", "264", "35", "531", "684", "7", "473", "80"},
        {"9", "597", "024", "1", "419", "246", "35", "531", "648", "7", "473", "80"},
    };
    for (int b = 0; b < 12; ++b) {
        CHECK(branch_element(b) == elements[orders[0][b][0] - '0']);
        CHECK(hidden_stems(b) == hidden_stems(b, 1));
        for (int order : {1, 2}) {
            const char* expected = orders[order - 1][b];
            for (int s : hidden_stems(b, order)) CHECK(s == (*expected ? *expected++ - '0' : -1));
        }
    }
}

void check_cycle() {
    constexpr std::array<int, 2> empty[] = {{10,11}, {8,9}, {6,7}, {4,5}, {2,3}, {0,1}};
    for (int i = 0; i < 60; ++i) {
        const BaziPillar p{i % 10, i % 12};
        CHECK(p.stem % 2 == p.branch % 2);
        CHECK(sexagenary(p) == i);
        CHECK(sexagenary(p) / 2 == i / 2);
        CHECK(void_branches(p) == empty[i / 10]);
    }
    // Branch at each stage, from birth to nourishment (A = Xu, B = Hai).
    constexpr const char* stages[] = {
        "B0123456789A", "6543210BA987", "23456789AB01", "9876543210BA",
        "23456789AB01", "9876543210BA", "56789AB01234", "0BA987654321",
        "89AB01234567", "3210BA987654",
    };
    for (int s = 0; s < 10; ++s) {
        for (int i = 0; i < 12; ++i) {
            const auto branch = [i](const char* row) {
                return row[i] >= 'A' ? row[i] - 'A' + 10 : row[i] - '0';
            };
            CHECK(growth_stage(s, branch(stages[s])) == i);
            const int water = s == 4 ? 8 : s == 5 ? 9 : s;
            CHECK(growth_stage(s, branch(stages[water]), 2) == i);
        }
    }
}

void check_palaces(const Natal& natal, Palaces expected) {
    const auto actual = palaces(natal);
    for (auto field : {&Palaces::origin, &Palaces::breath, &Palaces::life, &Palaces::body}) {
        CHECK((actual.*field).stem == (expected.*field).stem);
        CHECK((actual.*field).branch == (expected.*field).branch);
    }
}
}  // namespace

int main() {
    check_traits();
    check_cycle();
    // Traditional one-based month/hour arithmetic, including sums of 12 and 14.
    for (int month = 1; month <= 12; ++month) {
        for (int hour = 1; hour <= 12; ++hour) {
            const auto p = palaces({{{0,0}, {(month+1)%10, (month+1)%12}, {0,0},
                                     {(hour-1)%10, hour-1}}});
            const int sum = month + (hour <= 2 ? hour + 10 : hour - 2);
            const int life = (sum >= 14 ? 26 : 14) - sum;
            const int body = month + hour > 12 ? month + hour - 12 : month + hour;
            CHECK(sexagenary(p.life) == life + 1);
            CHECK(sexagenary(p.body) == body + 1);
        }
    }
    // Body pillars from 6tail/lunar-python test/EightCharTest.py, test_shen_gong[1-3].
    check_palaces({{{1,11}, {4,0}, {9,7}, {3,5}}}, {{5,3}, {4,6}, {4,0}, {8,6}});
    check_palaces({{{0,10}, {1,11}, {2,2}, {5,1}}}, {{2,2}, {7,11}, {5,5}, {3,1}});
    check_palaces({{{6,6}, {4,0}, {6,10}, {5,3}}}, {{5,3}, {1,3}, {4,2}, {6,4}});
    check_palaces({{{9,9}, {3,5}, {0,4}, {2,2}}}, {{4,8}, {5,9}, {8,10}, {6,8}});
}
