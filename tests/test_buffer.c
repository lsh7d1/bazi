#include "bazi.h"
#include <stdio.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "%d: %s\n", __LINE__, #x); return 1; } } while (0)

int main(int argc, char **argv) {
    /* protoc --encode=bazi.v1.ExpandLuckRequest: 2024-02-10 16:00:00 mainland,
       male; annual nodes for 2025..2144. The first 23 bytes form ChartRequest. */
    uint8_t request[] = {
        0x0a, 0x15, 0x0a, 0x07, 0x08, 0xe8, 0x0f, 0x10, 0x02, 0x18, 0x0a, 0x18,
        0x10, 0x20, 0x00, 0x28, 0x00, 0x38, 0x01, 0x60, 0x01, 0x68, 0x01,
        0x1a, 0x08, 0x08, 0x03, 0x10, 0xe9, 0x0f, 0x18, 0xe0, 0x10
    };
    BaziEngine *engine = NULL;
    CHECK(argc == 3 && bazi_create_v1(argv[1], argv[2], &engine) == BAZI_OK);
    BaziBuffer *chart = NULL, *luck = NULL, *info = NULL;
    CHECK(bazi_engine_info_v1(engine, &info) == BAZI_OK);
    CHECK(bazi_compute_chart_v1(engine, request, 23, &chart) == BAZI_OK);
    CHECK(bazi_expand_luck_v1(engine, request, sizeof request, &luck) == BAZI_OK);
    BaziBuffer *out = info;
    CHECK(bazi_compute_chart_v1(NULL, request, 23, &out) == BAZI_INVALID && !out);
    CHECK(bazi_compute_chart_v1(engine, NULL, 0, &out) == BAZI_INVALID && !out);
    CHECK(bazi_compute_chart_v1(engine, request, 23, NULL) == BAZI_INVALID);
    CHECK(bazi_expand_luck_v1(engine, request, 65537, &out) == BAZI_RANGE && !out);
    CHECK(bazi_compute_chart_v1(engine, request, 22, &out) == BAZI_INVALID_PROTOBUF && !out);
    CHECK(bazi_expand_luck_v1(engine, request, sizeof request - 1, &out) == BAZI_INVALID_PROTOBUF && !out);
    size_t n = 1;
    CHECK(!bazi_buffer_data(NULL, &n) && n == 0);
    CHECK(!bazi_buffer_data(chart, NULL));
    const uint8_t *data = bazi_buffer_data(chart, &n);
    CHECK(data && n > 256);
    uint8_t prefix[256];
    memcpy(prefix, data, sizeof prefix);
    memset(request, 0, sizeof request);
    bazi_destroy(engine);
    size_t size;
    CHECK(bazi_buffer_data(chart, &size) == data && size == n && !memcmp(data, prefix, sizeof prefix));
    CHECK(bazi_buffer_data(luck, &size) && size > n);
    CHECK(bazi_buffer_data(info, &size) && size);
    bazi_buffer_destroy(NULL);
    bazi_buffer_destroy(info);
    bazi_buffer_destroy(chart);
    bazi_buffer_destroy(luck);
    return 0;
}
