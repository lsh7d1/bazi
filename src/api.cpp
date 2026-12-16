#include "chart.hpp"
#include "civil.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <memory>
#include <new>
#include <vector>

using namespace bazi;

namespace {
constexpr size_t max_pack = 16 * 1024 * 1024;

template<class F> BaziStatus protect(F fn) noexcept {
    try { return fn(); }
    catch (const std::bad_alloc&) { return BAZI_NO_MEMORY; }
    catch (...) { return BAZI_INTERNAL; }
}

template<class T> bool prepare(T* out) {
    if (!out || out->struct_size < sizeof(T)) return false;
    const auto size = out->struct_size;
    *out = {};
    out->struct_size = size;
    return true;
}

BaziStatus read_file(const char* path, std::vector<uint8_t>& data) {
    if (!path || !*path) return BAZI_INVALID;
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    if (!file) return BAZI_IO;
    const auto size = file.tellg();
    if (size <= 0 || size > static_cast<std::streamoff>(max_pack)) return BAZI_BAD_PACK;
    data.resize(static_cast<size_t>(size));
    file.seekg(0);
    if (!file.read(reinterpret_cast<char*>(data.data()), size)) return BAZI_IO;
    return file.peek() == std::char_traits<char>::eof() ? BAZI_OK : BAZI_IO;
}
} // namespace

extern "C" {
uint32_t bazi_abi_version(void) { return BAZI_ABI_VERSION; }

BaziStatus bazi_create_from_memory_v1(const uint8_t* tz, size_t tz_size,
    const uint8_t* astro, size_t astro_size, BaziEngine** out) {
    if (!out) return BAZI_INVALID;
    *out = nullptr;
    if (!tz || !astro) return BAZI_INVALID;
    if (!tz_size || tz_size > max_pack || !astro_size || astro_size > max_pack) return BAZI_BAD_PACK;
    return protect([&] {
        auto engine = std::make_unique<BaziEngine>();
        engine->zones = Zones::load(tz, tz_size);
        if (!engine->zones || !engine->sky.load(astro, astro_size)) return BAZI_BAD_PACK;
        *out = engine.release();
        return BAZI_OK;
    });
}

BaziStatus bazi_create_v1(const char* tz_path, const char* astro_path, BaziEngine** out) {
    if (!out) return BAZI_INVALID;
    *out = nullptr;
    return protect([&] {
        std::vector<uint8_t> tz, astro;
        auto status = read_file(tz_path, tz);
        if (status != BAZI_OK) return status;
        status = read_file(astro_path, astro);
        if (status != BAZI_OK) return status;
        return bazi_create_from_memory_v1(tz.data(), tz.size(), astro.data(), astro.size(), out);
    });
}

void bazi_destroy(BaziEngine* engine) { delete engine; }

BaziStatus bazi_info_v1(const BaziEngine* engine, BaziInfoV1* out) {
    if (!engine || !prepare(out)) return BAZI_INVALID;
    return protect([&] {
        out->astronomy_model = 1;
        const char* version = engine->zones->version();
        if (std::strlen(version) >= sizeof(out->tzdb)) return BAZI_BAD_PACK;
        std::strcpy(out->tzdb, version);
        out->first_term_year = Astronomy::first_year;
        out->last_term_year = Astronomy::last_year;
        out->moon_count = static_cast<uint32_t>(engine->sky.moons.size());
        out->eot_count = Astronomy::eot_count;
        out->eot_start_tt_us = Astronomy::eot_start;
        out->eot_step_us = day_us;
        out->confirmed_until_unix_sec = engine->sky.scale.confirmed_until_unix_sec();
        return BAZI_OK;
    });
}

BaziStatus bazi_resolve_v1(const BaziEngine* engine, const BaziRequestV1* req, BaziInstantV1* out) {
    if (!engine || !req || req->struct_size < sizeof(*req) || !prepare(out)) return BAZI_INVALID;
    return protect([&] { return engine->resolve(*req, *out); });
}

BaziStatus bazi_solar_v1(const BaziEngine* engine, int64_t unix_us, double longitude, BaziSolarV1* out) {
    if (!engine || !prepare(out) || !std::isfinite(longitude) || std::abs(longitude) > 180) return BAZI_INVALID;
    return protect([&] { return engine->sky.solar(unix_us, longitude, *out) ? BAZI_OK : BAZI_RANGE; });
}

BaziStatus bazi_term_v1(const BaziEngine* engine, int32_t year, int32_t term, BaziEvent* out) {
    if (!engine || !out || term < 0 || term >= 24) return BAZI_INVALID;
    if (year < Astronomy::first_year || year > Astronomy::last_year) return BAZI_RANGE;
    return protect([&] {
        const auto index = (year - Astronomy::first_year) * 24 + term;
        *out = engine->sky.event(engine->sky.terms[index], term);
        return BAZI_OK;
    });
}

BaziStatus bazi_moons_v1(const BaziEngine* engine, int64_t tt_us, BaziEvent* prev, BaziEvent* next) {
    if (!engine || !prev || !next || prev == next) return BAZI_INVALID;
    return protect([&] {
        const auto& moons = engine->sky.moons;
        const auto it = std::upper_bound(moons.begin(), moons.end(), tt_us);
        if (it == moons.begin() || it == moons.end()) return BAZI_RANGE;
        *prev = engine->sky.event(*(it-1), -1);
        *next = engine->sky.event(*it, -1);
        return BAZI_OK;
    });
}

BaziStatus bazi_lunar_from_day_v1(const BaziEngine* engine, int32_t year, int32_t month,
                                  int32_t day, BaziLunar* out) {
    if (!engine || !out) return BAZI_INVALID;
    if (year < 1900 || year > 2220) return BAZI_RANGE;
    if (!valid_date(year, month, day)) return BAZI_INVALID;
    return protect([&] {
        const auto d = cctz::civil_day(year, month, day) - epoch_day;
        return engine->sky.lunar.from_day(static_cast<int32_t>(d), out) ? BAZI_OK : BAZI_RANGE;
    });
}

BaziStatus bazi_day_from_lunar_v1(const BaziEngine* engine, const BaziLunar* date, BaziDate* out) {
    if (!engine || !date || !out) return BAZI_INVALID;
    if (date->year < 1899 || date->year > 2220) return BAZI_RANGE;
    return protect([&] {
        int32_t day;
        if (!engine->sky.lunar.to_day(*date, &day)) return BAZI_INVALID;
        const auto d = epoch_day + day;
        if (d.year() < 1900 || d.year() > 2220) return BAZI_RANGE;
        *out = {static_cast<int32_t>(d.year()), d.month(), d.day()};
        return BAZI_OK;
    });
}

BaziStatus bazi_compute_v1(const BaziEngine* engine, const BaziRequestV1* req, BaziChartV1* out) {
    if (!engine || !req || req->struct_size < sizeof(*req) || !prepare(out)) return BAZI_INVALID;
    return protect([&] { return engine->compute(*req, *out); });
}
} // extern "C"
