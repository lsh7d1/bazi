#include "bazi/v1/chart.upb.h"
#include "bazi/v1/common.upb.h"
#include "bazi/v1/shensha.upb.h"

#include <cstdio>
#include <memory>
#include <string>

#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "%d: %s\n", __LINE__, #x); return 1; } } while (0)

int main() {
    using Arena = std::unique_ptr<upb_Arena, decltype(&upb_Arena_Free)>;
    Arena arena(upb_Arena_New(), upb_Arena_Free);
    CHECK(arena);
    auto* message = bazi_v1_ChartResponse_new(arena.get());
    CHECK(message);
    auto* result = bazi_v1_ChartResponse_mutable_result(message, arena.get());
    CHECK(result);
    auto* hit = bazi_v1_ChartResult_add_hits(result, arena.get());
    CHECK(hit);
    auto* ref = bazi_v1_ShenShaHit_add_evidence(hit, arena.get());
    CHECK(ref);
    bazi_v1_EntityRef_set_hidden_index(ref, 0);
    CHECK(bazi_v1_ShenShaHit_add_evidence(hit, arena.get()));

    size_t size = 0;
    const char* bytes = bazi_v1_ChartResponse_serialize(message, arena.get(), &size);
    CHECK(bytes && size);
    const std::string copy(bytes, size);
    arena.reset(upb_Arena_New());
    CHECK(arena);
    const auto* parsed = bazi_v1_ChartResponse_parse(copy.data(), copy.size(), arena.get());
    CHECK(parsed && bazi_v1_ChartResponse_has_result(parsed) && !bazi_v1_ChartResponse_has_error(parsed));
    const auto* hits = bazi_v1_ChartResult_hits(bazi_v1_ChartResponse_result(parsed), &size);
    CHECK(hits && size == 1);
    const auto* refs = bazi_v1_ShenShaHit_evidence(hits[0], &size);
    CHECK(refs && size == 2);
    CHECK(bazi_v1_EntityRef_has_hidden_index(refs[0]) && bazi_v1_EntityRef_hidden_index(refs[0]) == 0);
    CHECK(!bazi_v1_EntityRef_has_hidden_index(refs[1]));
    CHECK(!bazi_v1_ChartResponse_parse(copy.data(), copy.size() - 1, arena.get()));
    return 0;
}
