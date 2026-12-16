#include "scale.hpp"

#include <cstdlib>
#include <fstream>
#include <iostream>
#include <iterator>
#include <vector>

namespace {

void check(bool ok, int line) {
    if (!ok) {
        std::cerr << "time scale check failed at line " << line << '\n';
        std::exit(1);
    }
}
#define CHECK(expr) check((expr), __LINE__)

constexpr int64_t j2000 = 946'728'000'000'000;

}  // namespace

int main(int argc, char** argv) {
    CHECK(argc == 2);
    std::ifstream input(argv[1], std::ios::binary);
    CHECK(input.good());
    // Test the embedded time-scale section in the actual deployment pack.
    input.seekg(52);
    uint32_t bytes = 0;
    CHECK(input.read(reinterpret_cast<char*>(&bytes), sizeof(bytes)).good());
    CHECK(bytes > 1200 && bytes < 1024 * 1024);
    input.seekg(-static_cast<std::streamoff>(bytes), std::ios::end);
    std::vector<uint8_t> data(std::istreambuf_iterator<char>(input), {});
    CHECK(data.size() == bytes);
    bazi::Scale scale;
    CHECK(scale.load(data.data(), data.size()));
    CHECK(!scale.load(nullptr, data.size()));
    for (size_t n : {size_t{0}, size_t{31}, data.size() - 1}) CHECK(!scale.load(data.data(), n));
    data.push_back(0);
    CHECK(!scale.load(data.data(), data.size()));
    data.pop_back();
    for (size_t i : {0, 8, 12, 16, 24, 28, 32, 48, 100, 1040, 1200}) {
        data[i] ^= 1;
        CHECK(!scale.load(data.data(), data.size()));
        data[i] ^= 1;
    }
    data.clear();
    data.shrink_to_fit();

    const auto offset = [&scale](int64_t u) { return scale.to_tt(u) + j2000 - u; };
    // Skyfield UT1 reference values; weekly interpolation spans spline joins.
    CHECK(offset(-2'303'596'800'000'000) == -4'474'433);
    CHECK(std::abs(offset(-2'272'060'800'000'000) + 3'855'033) <= 1000);
    CHECK(std::abs(offset(-2'208'988'800'000'000) + 1'975'435) <= 1000);
    CHECK(std::abs(offset(-1'562'198'400'000'000) - 21'908'693) <= 1000);
    CHECK(std::abs(offset(-631'152'000'000'000) - 28'932'000) <= 1000);
    CHECK(std::abs(offset(-315'705'600'000'000) - 33'071'182) <= 1000);
    CHECK(offset(-315'619'200'000'001) == 33'072'098);

    // ERFA dat() plus 32.184 s at segment boundaries and at 12:00:00.123456.
    CHECK(offset(-315'619'200'000'000) == 33'127'482);
    CHECK(offset(-307'713'599'876'544) == 33'246'066);
    CHECK(offset(-265'680'000'000'001) == 33'881'570);
    CHECK(offset(-265'680'000'000'000) == 33'831'570);
    CHECK(offset(-233'063'999'876'544) == 34'282'016);
    CHECK(offset(-194'615'999'876'544) == 34'881'840);
    CHECK(offset(-147'355'199'876'544) == 35'980'298);
    CHECK(offset(-105'105'599'876'544) == 37'130'914);
    CHECK(offset(-49'982'399'876'544) == 38'684'610);
    CHECK(offset(0) == 40'184'082);
    CHECK(offset(63'028'800'123'456) == 42'074'946);
    CHECK(offset(63'072'000'000'000) == 42'184'000);
    CHECK(scale.to_tt(j2000 - 64'184'000) == 0);
    CHECK(scale.to_unix(0) == j2000 - 64'184'000);

    const int64_t leaps[] = {78'796'800, 94'694'400, 126'230'400, 157'766'400, 189'302'400,
        220'924'800, 252'460'800, 283'996'800, 315'532'800, 362'793'600, 394'329'600,
        425'865'600, 489'024'000, 567'993'600, 631'152'000, 662'688'000, 709'948'800,
        741'484'800, 773'020'800, 820'454'400, 867'715'200, 915'148'800, 1'136'073'600,
        1'230'768'000, 1'341'100'800, 1'435'708'800, 1'483'228'800};
    int64_t expected = 42'184'000;
    for (int64_t sec : leaps) {
        const int64_t u = sec * 1'000'000;
        CHECK(offset(u - 1) == expected);
        expected += 1'000'000;
        CHECK(offset(u) == expected);
        CHECK(scale.to_unix(scale.to_tt(u - 1)) == u - 1);
        CHECK(scale.to_unix(scale.to_tt(u) - 500'000) == u - 1);
        CHECK(scale.to_unix(scale.to_tt(u)) == u);
    }

    constexpr int64_t cutoff = 1'798'761'600'000'000;
    CHECK(scale.confirmed_until_unix_sec() == cutoff / 1'000'000);
    CHECK(!scale.predicted(-2'208'988'800'000'000));
    CHECK(!scale.predicted(cutoff - 1));
    CHECK(scale.predicted(cutoff));
    CHECK(offset(cutoff - 1) == 69'184'000);
    CHECK(offset(cutoff) == 69'184'000);
    constexpr int64_t end = 8'078'572'800'000'000;
    CHECK(scale.predicted(end - 1));
    CHECK(offset(end - 1) == 69'184'000);
    CHECK(scale.to_unix(scale.to_tt(end - 1)) == end - 1);
    for (int64_t u = -2'303'596'800'000'000; u < end; u += 86'400'123'457) {
        CHECK(std::abs(scale.to_unix(scale.to_tt(u)) - u) <= 1);
        if (u >= cutoff) CHECK(offset(u) == 69'184'000);
    }
}
