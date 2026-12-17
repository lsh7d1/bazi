#include "codec.hpp"
#include "time_codec.hpp"

namespace bazi::codec {
namespace {
void stem(bazi_v1_StemInfo* out, int day, int value, bool master) {
    bazi_v1_StemInfo_set_stem(out, value + 1);
    bazi_v1_StemInfo_set_element(out, stem_element(value) + 1);
    bazi_v1_StemInfo_set_polarity(out, value % 2 + 1);
    bazi_v1_StemInfo_set_ten_god(out, ten_god(day, value) + 1);
    bazi_v1_StemInfo_set_day_master(out, master);
}

void pillar(upb_Arena* a, bazi_v1_Pillar* out, const Reading& r, BaziPillar p, int slot) {
    const int day = r.natal[2].stem;
    const int cycle = sexagenary(p);
    bazi_v1_Pillar_set_slot(out, slot);
    bazi_v1_Pillar_set_cycle(out, cycle + 1);
    stem(checked(bazi_v1_Pillar_mutable_stem(out, a)), day, p.stem, slot == 3);
    bazi_v1_Pillar_set_branch(out, p.branch + 1);
    bazi_v1_Pillar_set_branch_element(out, branch_element(p.branch) + 1);
    bazi_v1_Pillar_set_branch_polarity(out, p.branch % 2 + 1);
    for (int value : hidden_stems(p.branch, r.rules.order)) {
        if (value >= 0) stem(checked(bazi_v1_Pillar_add_hidden(out, a)), day, value, false);
    }
    bazi_v1_Pillar_set_na_yin(out, cycle / 2 + 1);
    for (int branch : void_branches(p)) {
        if (!bazi_v1_Pillar_add_void_branches(out, branch + 1, a)) throw std::bad_alloc();
    }
    const auto empty = void_branches(r.natal[2]);
    bazi_v1_Pillar_set_in_day_void(out, p.branch == empty[0] || p.branch == empty[1]);
    bazi_v1_Pillar_set_day_growth(out, growth_stage(day, p.branch, r.rules.growth) + 1);
    bazi_v1_Pillar_set_self_growth(out, growth_stage(p.stem, p.branch, r.rules.growth) + 1);
}

void entity(bazi_v1_EntityRef* out, const Ref& ref) {
    bazi_v1_EntityRef_set_slot(out, ref.slot);
    bazi_v1_EntityRef_set_part(out, ref.part);
    if (ref.hidden >= 0) bazi_v1_EntityRef_set_hidden_index(out, ref.hidden);
    if (ref.node) bazi_v1_EntityRef_set_node_id(out, ref.node);
}

void hit(upb_Arena* a, bazi_v1_ShenShaHit* out, const Hit& h) {
    bazi_v1_ShenShaHit_set_shen_sha_id(out, h.id);
    bazi_v1_ShenShaHit_set_rule_id(out, h.rule);
    entity(checked(bazi_v1_ShenShaHit_mutable_target(out, a)), h.target);
    for (const auto& ref : h.evidence) entity(checked(bazi_v1_ShenShaHit_add_evidence(out, a)), ref);
}

int scope(const Relation& r) {
    unsigned layers = 0;
    for (const auto& p : r.participants) {
        layers |= p.ref.slot <= 4 ? 1u : 1u << (p.ref.slot - 4);
    }
    constexpr unsigned natal = 1, major = 2, minor = 4, year = 8, month = 16;
    switch (layers) {
    case natal: return bazi_v1_RELATION_SCOPE_NATAL;
    case major: case minor: case year: case month: return bazi_v1_RELATION_SCOPE_NODE;
    case major | natal: return bazi_v1_RELATION_SCOPE_LUCK_NATAL;
    case minor | natal: return bazi_v1_RELATION_SCOPE_MINOR_NATAL;
    case year | natal: return bazi_v1_RELATION_SCOPE_ANNUAL_NATAL;
    case year | major: return bazi_v1_RELATION_SCOPE_ANNUAL_LUCK;
    case month | natal: return bazi_v1_RELATION_SCOPE_MONTHLY_NATAL;
    case month | major: return bazi_v1_RELATION_SCOPE_MONTHLY_LUCK;
    case month | year: return bazi_v1_RELATION_SCOPE_MONTHLY_ANNUAL;
    default: return bazi_v1_RELATION_SCOPE_MIXED;
    }
}

void relation(upb_Arena* a, bazi_v1_Relation* out, const Relation& r) {
    bazi_v1_Relation_set_relation_id(out, r.id);
    bazi_v1_Relation_set_rule_id(out, r.rule);
    bazi_v1_Relation_set_scope(out, scope(r));
    bazi_v1_Relation_set_associated_element(out, r.element + 1);
    for (const auto& p : r.participants) {
        auto* participant = checked(bazi_v1_Relation_add_participants(out, a));
        bazi_v1_RelationParticipant_set_role(participant, p.role);
        entity(checked(bazi_v1_RelationParticipant_mutable_entity(participant, a)), p.ref);
    }
}

void instant(bazi_v1_Instant* out, const Astronomy& sky, int64_t tt) {
    const auto unix_us = sky.scale.to_unix(tt);
    write_instant(out, tt, unix_us, sky.flags(unix_us));
}

void start(upb_Arena* a, bazi_v1_LuckStart* out, const Astronomy& sky, const LuckStart& s) {
    bazi_v1_LuckStart_set_direction(out, s.direction);
    instant(checked(bazi_v1_LuckStart_mutable_instant(out, a)), sky, s.tt_us);
    bazi_v1_LuckStart_set_years(out, s.years);
    bazi_v1_LuckStart_set_months(out, s.months);
    bazi_v1_LuckStart_set_days(out, s.days);
    bazi_v1_LuckStart_set_hours(out, s.hours);
    bazi_v1_LuckStart_set_minutes(out, s.minutes);
    bazi_v1_LuckStart_set_seconds(out, s.seconds);
}

void node(upb_Arena* a, bazi_v1_LuckNode* out, const Astronomy& sky, const Reading& r, const LuckItem& item) {
    const auto& p = item.span;
    bazi_v1_LuckNode_set_node_id(out, item.id);
    pillar(a, checked(bazi_v1_LuckNode_mutable_pillar(out, a)), r, p.pillar, p.slot);
    instant(checked(bazi_v1_LuckNode_mutable_start(out, a)), sky, p.begin);
    instant(checked(bazi_v1_LuckNode_mutable_end(out, a)), sky, p.end);
    bazi_v1_LuckNode_set_step(out, p.index);
    bazi_v1_LuckNode_set_year(out, p.year);
    bazi_v1_LuckNode_set_month(out, p.month);
    for (const auto& link : item.links) relation(a, checked(bazi_v1_LuckNode_add_relations(out, a)), link);
    for (const auto& h : item.hits) hit(a, checked(bazi_v1_LuckNode_add_hits(out, a)), h);
}
} // namespace

void chart_result(upb_Arena* a, bazi_v1_ChartResult* out, const Astronomy& sky, const Reading& r) {
    write_time(a, checked(bazi_v1_ChartResult_mutable_time(out, a)), r.request, r.sex, r.chart);
    for (int i = 0; i < 4; ++i)
        pillar(a, checked(bazi_v1_ChartResult_add_pillars(out, a)), r, r.natal[i], i + 1);
    const auto ps = palaces(r.natal);
    pillar(a, checked(bazi_v1_ChartResult_mutable_fetal_origin(out, a)), r, ps.origin, 10);
    pillar(a, checked(bazi_v1_ChartResult_mutable_fetal_breath(out, a)), r, ps.breath, 13);
    pillar(a, checked(bazi_v1_ChartResult_mutable_life_palace(out, a)), r, ps.life, 11);
    pillar(a, checked(bazi_v1_ChartResult_mutable_body_palace(out, a)), r, ps.body, 12);
    for (const auto& link : relations(r.natal, r.rules.order))
        relation(a, checked(bazi_v1_ChartResult_add_relations(out, a)), link);
    if (r.rules.shen_sha == 1) {
        for (const auto& h : shensha(r.natal, r.sex)) hit(a, checked(bazi_v1_ChartResult_add_hits(out, a)), h);
    }
    if (r.start.direction) {
        start(a, checked(bazi_v1_ChartResult_mutable_luck_start(out, a)), sky, r.start);
        for (uint32_t step = 1; step <= 10; ++step) {
            Period p;
            if (!period(sky, r.chart, r.start, 5, step, 0, p)) break;
            node(a, checked(bazi_v1_ChartResult_add_major_luck(out, a)), sky, r, {p, step, {}, {}});
        }
    }
}

void luck_result(upb_Arena* a, bazi_v1_LuckResult* out, const Astronomy& sky,
                 const Reading& r, const Expansion& result) {
    write_day_decision(a, checked(bazi_v1_LuckResult_mutable_day_decision(out, a)), r.request.rollover, r.chart);
    for (int i = 0; i < 4; ++i)
        pillar(a, checked(bazi_v1_LuckResult_add_natal(out, a)), r, r.natal[i], i + 1);
    if (r.start.direction) start(a, checked(bazi_v1_LuckResult_mutable_luck_start(out, a)), sky, r.start);
    for (const auto& item : result.nodes) node(a, checked(bazi_v1_LuckResult_add_nodes(out, a)), sky, r, item);
    for (const auto& item : result.context) node(a, checked(bazi_v1_LuckResult_add_context(out, a)), sky, r, item);
}
} // namespace bazi::codec
