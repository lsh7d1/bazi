#include "bazi.h"

#include <atomic>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <iterator>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

#define CHECK(x) do { if (!(x)) { std::cerr << __LINE__ << ": " #x << '\n'; std::abort(); } } while (false)
using Bytes = std::vector<uint8_t>;
using Engine = std::shared_ptr<BaziEngine>;

Bytes read(const char* path) {
    std::ifstream f(path, std::ios::binary);
    CHECK(f);
    return {std::istreambuf_iterator<char>(f), {}};
}

Engine load(const Bytes& tz, const Bytes& astro) {
    BaziEngine* ptr = nullptr;
    CHECK(bazi_create_from_memory_v1(tz.data(), tz.size(), astro.data(), astro.size(), &ptr) == BAZI_OK);
    return Engine(ptr, bazi_destroy);
}

void reject(const Bytes& tz, const Bytes& astro) {
    BaziEngine* ptr = nullptr;
    CHECK(bazi_create_from_memory_v1(tz.data(), tz.size(), astro.data(), astro.size(), &ptr) == BAZI_BAD_PACK);
    CHECK(!ptr);
}

int main(int argc, char** argv) {
    CHECK(argc == 3);
    auto tz = read(argv[1]);
    auto astro = read(argv[2]);
    Engine active = load(tz, astro);
    const auto snapshot = active;
    for (size_t i : {0, 8, 12, 16, 20, 24, 28, 32, 40, 48, 52, 56, 71}) {
        astro.at(i) ^= 128;
        reject(tz, astro);
        astro.at(i) ^= 128;
    }
    astro.back() ^= 1;
    reject(tz, astro);
    astro.back() ^= 1;
    auto cut = astro;
    cut.pop_back();
    reject(tz, cut);
    auto bad = tz;
    bad[0] = 0;
    reject(bad, astro);
    CHECK(active == snapshot);
    tz.at(32) = '3'; // distinct synthetic version, same IDs
    const auto replacement = load(tz, astro);
    tz = {};
    astro = {};
    std::mutex lock;
    std::atomic<bool> start{false};
    std::vector<std::thread> readers;
    for (int i = 0; i < 8; ++i) {
        readers.emplace_back([&] {
            while (!start.load()) std::this_thread::yield();
            for (int j = 0; j < 2000; ++j) {
                Engine held;
                { std::lock_guard<std::mutex> guard(lock); held = active; }
                BaziInfoV1 info{};
                info.struct_size = sizeof(info);
                CHECK(bazi_info_v1(held.get(), &info) == BAZI_OK);
                CHECK(info.tzdb[0] == (held == snapshot ? '2' : '3'));
                BaziRequestV1 req{};
                req.struct_size = sizeof(req);
                req.region = BAZI_MAINLAND;
                req.civil = {1990, 6, 15, 12, 0, 0, j};
                BaziChartV1 result{};
                result.struct_size = sizeof(result);
                CHECK(bazi_compute_v1(held.get(), &req, &result) == BAZI_OK);
                CHECK(result.instant.unix_us == 645418800000000LL + j);
            }
        });
    }
    start.store(true);
    for (int i = 0; i < 5000; ++i) {
        std::lock_guard<std::mutex> guard(lock);
        active = i % 2 ? replacement : snapshot;
    }
    for (auto& reader : readers) reader.join();
    CHECK(active == replacement && snapshot != active);
}
