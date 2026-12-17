#include "codec.hpp"
#include "notice_codec.hpp"
#include "time_codec.hpp"

#include <cstdio>
#include <memory>

using namespace bazi;
using namespace bazi::codec;

namespace {
using Arena = std::unique_ptr<upb_Arena, decltype(&upb_Arena_Free)>;
Arena make_arena() { return Arena(checked(upb_Arena_New()), upb_Arena_Free); }
} // namespace

struct BaziBuffer {
    Arena storage = make_arena();
    char* data = nullptr;
    size_t size = 0;
};

namespace {
void info(upb_Arena* a, bazi_v1_EngineInfo* out, const BaziEngine& engine) {
    auto* version = checked(static_cast<char*>(upb_Arena_Malloc(a, 32)));
    std::snprintf(version, 32, "1.1-%08x", engine.sky.scale_revision);
    bazi_v1_EngineInfo_set_astropack_version(out, upb_StringView_FromString(version));
    bazi_v1_EngineInfo_set_tzdb_version(out, upb_StringView_FromString(engine.zones->version()));
    bazi_v1_EngineInfo_set_engine_version(out, upb_StringView_FromString(BAZI_ENGINE_VERSION));
    bazi_v1_EngineInfo_set_rules_version(out, upb_StringView_FromString("1.0.0"));
    bazi_v1_EngineInfo_set_catalog_version(out, upb_StringView_FromString("1.1.0"));
    bazi_v1_EngineInfo_set_confirmed_before_unix_sec(out, engine.sky.scale.confirmed_until_unix_sec());
    bazi_v1_EngineInfo_set_abi_version(out, BAZI_ABI_VERSION);
    bazi_v1_EngineInfo_set_astronomy_model(out, 1);
}

bool resolve(const bazi_v1_BaziRuleOptions* input, Rules& r) {
    if (!input) return true;
    const auto set = [](int& value, int requested, int max) {
        if (requested < 0 || requested > max) return false;
        if (requested) value = requested;
        return true;
    };
    return bazi_v1_BaziRuleOptions_rule_set_id(input) <= 1 &&
        set(r.rollover, bazi_v1_BaziRuleOptions_day_rollover(input), 2) &&
        set(r.order, bazi_v1_BaziRuleOptions_hidden_order(input), 2) &&
        set(r.growth, bazi_v1_BaziRuleOptions_growth_rule(input), 2) &&
        set(r.direction, bazi_v1_BaziRuleOptions_direction(input), 3) &&
        set(r.conversion, bazi_v1_BaziRuleOptions_conversion(input), 2) &&
        set(r.shen_sha, bazi_v1_BaziRuleOptions_shen_sha(input), 2);
}

int prepare(upb_Arena* a, const BaziEngine& engine, const bazi_v1_ChartInput* input,
            const bazi_v1_BaziRuleOptions* options, bazi_v1_Metadata* meta,
            bazi_v1_Diagnostics* diag, Reading& r) {
    info(a, checked(bazi_v1_Metadata_mutable_versions(meta, a)), engine);
    if (!resolve(options, r.rules)) return bazi_v1_ERROR_CODE_RULE;
    auto* rules = checked(bazi_v1_Metadata_mutable_resolved_rules(meta, a));
    bazi_v1_BaziRuleOptions_set_rule_set_id(rules, 1);
    bazi_v1_BaziRuleOptions_set_day_rollover(rules, r.rules.rollover);
    bazi_v1_BaziRuleOptions_set_hidden_order(rules, r.rules.order);
    bazi_v1_BaziRuleOptions_set_growth_rule(rules, r.rules.growth);
    bazi_v1_BaziRuleOptions_set_direction(rules, r.rules.direction);
    bazi_v1_BaziRuleOptions_set_conversion(rules, r.rules.conversion);
    bazi_v1_BaziRuleOptions_set_shen_sha(rules, r.rules.shen_sha);
    r.request.rollover = r.rules.rollover - 1;
    if (const auto error = read_time(input, engine, r.request, r.sex)) return error;
    const auto status = engine.compute(r.request, r.chart);
    write_diagnostics(a, diag, engine, r.request, r.chart, status);
    switch (status) {
    case BAZI_OK: break;
    case BAZI_FOLD: return bazi_v1_ERROR_CODE_FOLD;
    case BAZI_GAP: return bazi_v1_ERROR_CODE_GAP;
    case BAZI_RANGE: return bazi_v1_ERROR_CODE_RANGE;
    default: return bazi_v1_ERROR_CODE_INPUT;
    }
    r.natal = {r.chart.year, r.chart.month, r.chart.day, r.chart.hour};
    if ((r.sex || r.rules.direction != 1) &&
        !luck_start(engine.sky, r.chart, r.sex, r.rules.direction, r.rules.conversion, r.start))
        return bazi_v1_ERROR_CODE_RANGE;
    return 0;
}

int query(const bazi_v1_LuckQuery* q, const Astronomy& sky, const Reading& r, Expansion& out) {
    if (!q) return bazi_v1_ERROR_CODE_QUERY;
    const int kind = bazi_v1_LuckQuery_kind(q);
    const auto first = bazi_v1_LuckQuery_first(q);
    const auto last = bazi_v1_LuckQuery_last(q) ? bazi_v1_LuckQuery_last(q) : first;
    const auto month = bazi_v1_LuckQuery_month(q);
    if (kind < 1 || kind > 4 || first == 0 || last < first || last > 2220 ||
        (kind == 4 ? month > 12 : month != 0)) return bazi_v1_ERROR_CODE_QUERY;
    const auto per_year = (kind == 4 && !month) ? 12u : 1u;
    if ((last - first + 1) * per_year > 120) return bazi_v1_ERROR_CODE_QUERY;
    if (kind <= 2 && !r.start.direction) return bazi_v1_ERROR_CODE_DIRECTION;
    if (!expand(sky, r, kind + 4, first, last, month, out)) return bazi_v1_ERROR_CODE_RANGE;
    return 0;
}

BaziStatus decode(upb_Arena* a, const uint8_t* bytes, size_t size, void* message,
                  const upb_MiniTable* table) {
    const auto status = upb_Decode(reinterpret_cast<const char*>(bytes), size,
        static_cast<upb_Message*>(message), table, nullptr, 0, a);
    if (status == kUpb_DecodeStatus_OutOfMemory) return BAZI_NO_MEMORY;
    return status == kUpb_DecodeStatus_Ok ? BAZI_OK : BAZI_INVALID_PROTOBUF;
}

BaziStatus encode(const void* message, const upb_MiniTable* table, BaziBuffer** out) {
    auto result = std::make_unique<BaziBuffer>();
    const auto status = upb_Encode(static_cast<const upb_Message*>(message), table, 0,
        result->storage.get(), &result->data, &result->size);
    if (status == kUpb_EncodeStatus_OutOfMemory) return BAZI_NO_MEMORY;
    if (status != kUpb_EncodeStatus_Ok) return BAZI_INTERNAL;
    *out = result.release();
    return BAZI_OK;
}

enum class Operation { info, chart, luck };
BaziStatus run(Operation op, const BaziEngine* engine, const uint8_t* bytes, size_t size,
               BaziBuffer** out) noexcept {
    if (!out) return BAZI_INVALID;
    *out = nullptr;
    if (!engine || (!bytes && op != Operation::info)) return BAZI_INVALID;
    if (size > 65536) return BAZI_RANGE;
    try {
        auto arena = make_arena();
        auto* a = arena.get();
        if (op == Operation::info) {
            auto* response = checked(bazi_v1_EngineInfo_new(a));
            info(a, response, *engine);
            return encode(response, &bazi__v1__EngineInfo_msg_init, out);
        }
        Reading r;
        if (op == Operation::chart) {
            auto* req = checked(bazi_v1_ChartRequest_new(a));
            if (auto status = decode(a, bytes, size, req, &bazi__v1__ChartRequest_msg_init)) return status;
            auto* res = checked(bazi_v1_ChartResponse_new(a));
            const int error = prepare(a, *engine, bazi_v1_ChartRequest_input(req), bazi_v1_ChartRequest_rules(req),
                checked(bazi_v1_ChartResponse_mutable_metadata(res, a)),
                checked(bazi_v1_ChartResponse_mutable_diagnostics(res, a)), r);
            if (error) bazi_v1_BusinessError_set_code(checked(bazi_v1_ChartResponse_mutable_error(res, a)), error);
            else {
                chart_result(a, checked(bazi_v1_ChartResponse_mutable_result(res, a)), engine->sky, r);
                write_notices(a, r, bazi_v1_ChartResponse_diagnostics(res),
                              [&] { return bazi_v1_ChartResponse_add_notices(res, a); });
            }
            return encode(res, &bazi__v1__ChartResponse_msg_init, out);
        }
        auto* req = checked(bazi_v1_ExpandLuckRequest_new(a));
        if (auto status = decode(a, bytes, size, req, &bazi__v1__ExpandLuckRequest_msg_init)) return status;
        auto* res = checked(bazi_v1_ExpandLuckResponse_new(a));
        int error = prepare(a, *engine, bazi_v1_ExpandLuckRequest_input(req), bazi_v1_ExpandLuckRequest_rules(req),
            checked(bazi_v1_ExpandLuckResponse_mutable_metadata(res, a)),
            checked(bazi_v1_ExpandLuckResponse_mutable_diagnostics(res, a)), r);
        Expansion expansion;
        if (!error) error = query(bazi_v1_ExpandLuckRequest_query(req), engine->sky, r, expansion);
        if (error) bazi_v1_BusinessError_set_code(checked(bazi_v1_ExpandLuckResponse_mutable_error(res, a)), error);
        else {
            luck_result(a, checked(bazi_v1_ExpandLuckResponse_mutable_result(res, a)), engine->sky, r, expansion);
            write_notices(a, r, bazi_v1_ExpandLuckResponse_diagnostics(res),
                          [&] { return bazi_v1_ExpandLuckResponse_add_notices(res, a); });
        }
        return encode(res, &bazi__v1__ExpandLuckResponse_msg_init, out);
    } catch (const std::bad_alloc&) { return BAZI_NO_MEMORY; }
    catch (...) { return BAZI_INTERNAL; }
}
} // namespace

extern "C" {
BaziStatus bazi_engine_info_v1(const BaziEngine* engine, BaziBuffer** out) {
    return run(Operation::info, engine, nullptr, 0, out);
}
BaziStatus bazi_compute_chart_v1(const BaziEngine* engine, const uint8_t* data, size_t size, BaziBuffer** out) {
    return run(Operation::chart, engine, data, size, out);
}
BaziStatus bazi_expand_luck_v1(const BaziEngine* engine, const uint8_t* data, size_t size, BaziBuffer** out) {
    return run(Operation::luck, engine, data, size, out);
}
const uint8_t* bazi_buffer_data(const BaziBuffer* buffer, size_t* size) {
    if (!size) return nullptr;
    *size = buffer ? buffer->size : 0;
    return buffer ? reinterpret_cast<const uint8_t*>(buffer->data) : nullptr;
}
void bazi_buffer_destroy(BaziBuffer* buffer) { delete buffer; }
} // extern "C"
