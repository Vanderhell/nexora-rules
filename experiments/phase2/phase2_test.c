#include "phase2.h"
#include "reference.h"
#include <assert.h>
#include <stdint.h>
#include <string.h>

static uint32_t rng_next(uint32_t *x)
{
    *x ^= *x << 13; *x ^= *x >> 17; *x ^= *x << 5; return *x;
}

int main(void)
{
    p2_config c = {8u, 100u, 100000u, 10000u, P2_MAX_RULES, P2_MAX_WINDOW};
    assert(p2_config_valid(&c));
    p2_config bad = c; bad.tolerance_q = P2_Q + 1u; assert(!p2_config_valid(&bad));
    bad = c; bad.family_alpha_ppm = 0u; assert(!p2_config_valid(&bad));
    bad = c; bad.capacity = 0u; assert(!p2_config_valid(&bad));
    bad = c; bad.window = (uint16_t)(c.min_support - 1u); assert(!p2_config_valid(&bad));
    assert(!p2_evidence_observe(NULL, 0u, 0u));
    assert(!p2_windowed_observe(NULL, 0u, 0u));
    assert(!p2_beta_observe(NULL, 0u, 0u));
    assert(!p2_rule_violated(NULL, 0u));

    for (uint8_t features = 2u; features <= P2_FEATURES; ++features) {
        c.features = features; p2_evidence a, a2; p2_windowed b; p2_beta d;
        p2_evidence_init(&a, &c); p2_evidence_init(&a2, &c);
        p2_windowed_init(&b, &c); p2_beta_init(&d, &c);
        uint32_t seed = UINT32_C(0x91e10da5) ^ features;
        for (uint32_t i = 0; i < 5000u; ++i) {
            uint8_t mask = (uint8_t)((1u << features) - 1u);
            uint8_t value = (uint8_t)rng_next(&seed) & mask;
            uint8_t known = mask;
            if ((i % 19u) == 0u) known &= (uint8_t)~(1u << (i % features));
            value &= known;
            assert(p2_evidence_observe(&a, value, known));
            assert(p2_evidence_observe(&a2, value, known));
            assert(p2_windowed_observe(&b, value, known));
            assert(p2_beta_observe(&d, value, known));
            if ((i % 97u) == 0u) { p2_evidence_classify(&a); assert(p2_reference_check(&a, &b, &d)); }
        }
        p2_evidence_classify(&a); p2_evidence_classify(&a2);
        assert(memcmp(&a, &a2, sizeof(a)) == 0);
        assert(p2_reference_check(&a, &b, &d));
        assert(!p2_evidence_observe(&a, 0x80u, 0x00u));
        assert(!p2_evidence_observe(&a, 0x01u, 0x00u));
        assert(!p2_windowed_observe(&b, 0x01u, 0x00u));
        assert(!p2_beta_observe(&d, 0x01u, 0x00u));
    }

    c.features = 2u; c.min_support = 20u; c.window = 64u; c.capacity = 1u;
    p2_beta saturated; p2_beta_init(&saturated, &c);
    saturated.counts[0].good = UINT16_MAX;
    saturated.feature_known[0] = UINT16_MAX; saturated.feature_on[0] = 200u;
    saturated.feature_known[1] = UINT16_MAX; saturated.feature_on[1] = 200u;
    assert(p2_beta_observe(&saturated, 0u, 3u));
    assert(saturated.results[0].state == P2_UNKNOWN && saturated.results[0].saturated);

    p2_evidence over; p2_evidence_init(&over, &c);
    over.counts[0].good = UINT32_MAX; over.feature_known[0] = 1000u;
    over.feature_on[0] = 500u; over.feature_known[1] = 1000u; over.feature_on[1] = 500u;
    p2_evidence_classify(&over);
    assert(over.results[0].state == P2_UNKNOWN && over.results[0].saturated);

    uint32_t checked = 12u;
    assert(p2_alarm_count(NULL, NULL, 0u, 0u, 0u, &checked) == 0u && checked == 0u);
    assert(p2_alarm_count(NULL, NULL, 1u, 0u, 0u, &checked) == 0u && checked == 0u);
    assert(p2_alarm_count(NULL, NULL, 0u, 0u, 0u, NULL) == 0u);
    assert(p2_unknown_count(NULL, 4u) == 0u);
    p2_key invalid = {9u, 0u, 1u}; assert(!p2_rule_violated(&invalid, 3u));
    invalid = (p2_key){P2_IMPLICATION, 1u, 1u}; assert(!p2_rule_violated(&invalid, 3u));
    return 0;
}
