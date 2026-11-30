#include "phase2.h"
#include <string.h>

static uint16_t make_keys(uint8_t n, p2_key *keys)
{
    uint16_t k = 0;
    for (uint8_t i = 0; i < n; ++i)
        for (uint8_t j = 0; j < n; ++j)
            if (i != j) keys[k++] = (p2_key){P2_IMPLICATION, i, j};
    for (uint8_t i = 0; i < n; ++i)
        for (uint8_t j = (uint8_t)(i + 1u); j < n; ++j)
            keys[k++] = (p2_key){P2_EXCLUSION, i, j};
    return k;
}

int p2_config_valid(const p2_config *c)
{
    return c && c->features >= 2u && c->features <= P2_FEATURES &&
           c->min_support > 0u && c->tolerance_q <= P2_Q &&
           c->family_alpha_ppm > 0u && c->family_alpha_ppm <= 500000u &&
           c->capacity > 0u && c->capacity <= P2_MAX_RULES &&
           c->window <= P2_MAX_WINDOW &&
           (c->window == 0u || c->window >= c->min_support);
}

static int valid_observation(const p2_config *c, uint8_t value, uint8_t known)
{
    uint8_t valid = (uint8_t)((1u << c->features) - 1u);
    return ((value | known) & (uint8_t)~valid) == 0u && (value & (uint8_t)~known) == 0u;
}

static void count_one(const p2_key *key, p2_count *count, uint8_t value,
                      uint8_t known, int delta)
{
    uint8_t bi = (uint8_t)(1u << key->i), bj = (uint8_t)(1u << key->j);
    int eligible = 0, violation = 0;
    if (key->kind == P2_IMPLICATION) {
        eligible = (known & (uint8_t)(bi | bj)) == (uint8_t)(bi | bj) && (value & bi) != 0u;
        violation = eligible && (value & bj) == 0u;
    } else {
        eligible = (known & (uint8_t)(bi | bj)) == (uint8_t)(bi | bj) &&
                   (value & (uint8_t)(bi | bj)) != 0u;
        violation = eligible && (value & (uint8_t)(bi | bj)) == (uint8_t)(bi | bj);
    }
    if (!eligible) return;
    if (delta > 0) {
        if (violation) { if (count->bad < UINT32_MAX) ++count->bad; }
        else { if (count->good < UINT32_MAX) ++count->good; }
    } else {
        if (violation) { if (count->bad != 0u) --count->bad; }
        else { if (count->good != 0u) --count->good; }
    }
}

static uint64_t isqrt_floor(uint64_t x)
{
    uint64_t r = 0u, bit = UINT64_C(1) << 62;
    while (bit > x) bit >>= 2;
    while (bit != 0u) {
        if (x >= r + bit) { x -= r + bit; r = (r >> 1) + bit; }
        else r >>= 1;
        bit >>= 2;
    }
    return r;
}

static uint32_t sqrt_ceil(uint64_t x)
{
    uint64_t r = isqrt_floor(x);
    return (uint32_t)(r * r == x ? r : r + 1u);
}

static uint32_t ceil_log2(uint64_t x)
{
    uint32_t k = 0u;
    uint64_t v = 1u;
    while (v < x) { v <<= 1; ++k; }
    return k;
}

static void confidence_interval(uint32_t good, uint32_t bad, uint32_t tests,
                                uint16_t alpha_ppm, uint32_t *low, uint32_t *high)
{
    uint64_t n = (uint64_t)good + bad;
    uint32_t mean = (uint32_t)(((uint64_t)bad * P2_Q + n / 2u) / n);
    uint64_t ratio = ((uint64_t)2u * tests * P2_Q + alpha_ppm - 1u) / alpha_ppm;
    uint32_t k = ceil_log2(ratio);
    uint64_t radius2 = ((uint64_t)k * P2_Q * P2_Q + 2u * n - 1u) / (2u * n);
    uint32_t radius = sqrt_ceil(radius2);
    *low = mean > radius ? mean - radius : 0u;
    *high = mean + radius < P2_Q ? mean + radius : P2_Q;
}

static void retain(p2_config cfg, uint16_t n, p2_result *results,
                   uint8_t *retained, uint16_t *retained_n,
                   uint16_t *qualifying_n, uint16_t *dropped_n)
{
    uint16_t used = 0u;
    for (uint16_t i = 0; i < n; ++i) {
        if (results[i].state != P2_ASSOCIATION) continue;
        ++*qualifying_n;
        uint16_t q = 0u;
        while (q < used) {
            uint8_t prev = retained[q];
            if (results[i].high_q < results[prev].high_q ||
                (results[i].high_q == results[prev].high_q && results[i].support > results[prev].support) ||
                (results[i].high_q == results[prev].high_q && results[i].support == results[prev].support && i < prev)) break;
            ++q;
        }
        if (q >= cfg.capacity) { ++*dropped_n; continue; }
        uint16_t end = used < cfg.capacity ? used : (uint16_t)(cfg.capacity - 1u);
        for (uint16_t z = end; z > q; --z) retained[z] = retained[z - 1u];
        retained[q] = (uint8_t)i;
        if (used < cfg.capacity) ++used;
        else ++*dropped_n;
    }
    *retained_n = used;
}

static void classify_counts(const p2_config *cfg, uint16_t n, const p2_key *keys,
                            const p2_count *counts, const uint32_t *feature_known,
                            const uint32_t *feature_on, p2_result *results,
                            uint8_t *retained, uint16_t *retained_n,
                            uint16_t *qualifying_n, uint16_t *dropped_n)
{
    memset(results, 0, P2_MAX_RULES * sizeof(*results));
    memset(retained, 0, P2_MAX_RULES * sizeof(*retained));
    *retained_n = *qualifying_n = *dropped_n = 0u;
    for (uint16_t i = 0; i < n; ++i) {
        uint64_t total = (uint64_t)counts[i].good + counts[i].bad;
        p2_result *r = &results[i];
        r->key = keys[i]; r->support = total > UINT32_MAX ? UINT32_MAX : (uint32_t)total; r->bad = counts[i].bad;
        if (feature_known[keys[i].i] == UINT32_MAX || feature_known[keys[i].j] == UINT32_MAX ||
            feature_on[keys[i].i] == UINT32_MAX || feature_on[keys[i].j] == UINT32_MAX ||
            counts[i].good == UINT32_MAX || counts[i].bad == UINT32_MAX) {
            r->saturated = 1u; r->state = P2_UNKNOWN; r->high_q = P2_Q; continue;
        }
        if (feature_on[keys[i].i] < cfg->min_support ||
            feature_on[keys[i].j] < cfg->min_support ||
            feature_known[keys[i].i] - feature_on[keys[i].i] < cfg->min_support ||
            feature_known[keys[i].j] - feature_on[keys[i].j] < cfg->min_support) {
            r->state = P2_UNKNOWN; r->high_q = P2_Q; continue;
        }
        if (total < cfg->min_support) { r->state = P2_UNKNOWN; continue; }
        confidence_interval(counts[i].good, counts[i].bad, n, cfg->family_alpha_ppm, &r->low_q, &r->high_q);
        if (r->high_q <= cfg->tolerance_q) r->state = P2_ASSOCIATION;
        else if (r->low_q > cfg->tolerance_q) r->state = P2_NO_RELATION;
        else r->state = P2_UNKNOWN;
    }
    retain(*cfg, n, results, retained, retained_n, qualifying_n, dropped_n);
}

void p2_evidence_init(p2_evidence *m, const p2_config *c)
{
    if (!m) return;
    memset(m, 0, sizeof(*m));
    if (!p2_config_valid(c)) return;
    m->cfg = *c; m->rule_n = make_keys(c->features, m->keys);
}

int p2_evidence_observe(p2_evidence *m, uint8_t value, uint8_t known)
{
    if (!m || !p2_config_valid(&m->cfg) || !valid_observation(&m->cfg, value, known)) return 0;
    for (uint8_t i = 0; i < m->cfg.features; ++i) if ((known >> i) & 1u) {
        if (m->feature_known[i] < UINT32_MAX) ++m->feature_known[i];
        if (((value >> i) & 1u) && m->feature_on[i] < UINT32_MAX) ++m->feature_on[i];
    }
    for (uint16_t i = 0; i < m->rule_n; ++i) count_one(&m->keys[i], &m->counts[i], value, known, 1);
    return 1;
}

void p2_evidence_classify(p2_evidence *m)
{
    if (!m || !p2_config_valid(&m->cfg)) return;
    classify_counts(&m->cfg, m->rule_n, m->keys, m->counts, m->feature_known, m->feature_on, m->results,
                    m->retained, &m->retained_n, &m->qualifying_n, &m->dropped_n);
}

void p2_windowed_init(p2_windowed *m, const p2_config *c)
{
    if (!m) return;
    memset(m, 0, sizeof(*m));
    if (!p2_config_valid(c)) return;
    m->cfg = *c; m->rule_n = make_keys(c->features, m->keys);
}

int p2_windowed_observe(p2_windowed *m, uint8_t value, uint8_t known)
{
    if (!m || !p2_config_valid(&m->cfg) || m->cfg.window == 0u || !valid_observation(&m->cfg, value, known)) return 0;
    if (m->used == m->cfg.window) {
        p2_observation old = m->history[m->head];
        for (uint8_t i = 0; i < m->cfg.features; ++i) if ((old.known >> i) & 1u) {
            --m->feature_known[i]; if ((old.value >> i) & 1u) --m->feature_on[i];
        }
        for (uint16_t i = 0; i < m->rule_n; ++i) count_one(&m->keys[i], &m->counts[i], old.value, old.known, -1);
        m->head = (uint16_t)((m->head + 1u) % m->cfg.window); --m->used;
    }
    uint16_t at = (uint16_t)((m->head + m->used) % m->cfg.window);
    m->history[at] = (p2_observation){value, known}; ++m->used;
    for (uint8_t i = 0; i < m->cfg.features; ++i) if ((known >> i) & 1u) {
        ++m->feature_known[i]; if ((value >> i) & 1u) ++m->feature_on[i];
    }
    for (uint16_t i = 0; i < m->rule_n; ++i) count_one(&m->keys[i], &m->counts[i], value, known, 1);
    uint32_t known_counts[P2_FEATURES] = {0}, on[P2_FEATURES] = {0};
    for (uint8_t i = 0; i < m->cfg.features; ++i) { known_counts[i] = m->feature_known[i]; on[i] = m->feature_on[i]; }
    classify_counts(&m->cfg, m->rule_n, m->keys, m->counts, known_counts, on, m->results,
                    m->retained, &m->retained_n, &m->qualifying_n, &m->dropped_n);
    return 1;
}

static void classify_beta(p2_beta *m)
{
    memset(m->results, 0, sizeof(m->results)); memset(m->retained, 0, sizeof(m->retained));
    m->retained_n = m->qualifying_n = m->dropped_n = 0u;
    uint64_t family = (uint64_t)m->rule_n * P2_Q;
    for (uint16_t i = 0; i < m->rule_n; ++i) {
        uint64_t g = (uint64_t)m->counts[i].good + 1u, b = (uint64_t)m->counts[i].bad + 1u;
        uint32_t support = (uint32_t)m->counts[i].good + m->counts[i].bad;
        p2_result *r = &m->results[i]; r->key = m->keys[i]; r->support = support;
        r->bad = m->counts[i].bad;
        if (m->feature_known[m->keys[i].i] == UINT16_MAX || m->feature_known[m->keys[i].j] == UINT16_MAX ||
            m->feature_on[m->keys[i].i] == UINT16_MAX || m->feature_on[m->keys[i].j] == UINT16_MAX ||
            m->counts[i].good == UINT16_MAX || m->counts[i].bad == UINT16_MAX) {
            r->saturated = 1u; r->state = P2_UNKNOWN; r->high_q = P2_Q; continue;
        }
        if (m->feature_on[m->keys[i].i] < m->cfg.min_support ||
            m->feature_on[m->keys[i].j] < m->cfg.min_support ||
            (uint32_t)(m->feature_known[m->keys[i].i] - m->feature_on[m->keys[i].i]) < m->cfg.min_support ||
            (uint32_t)(m->feature_known[m->keys[i].j] - m->feature_on[m->keys[i].j]) < m->cfg.min_support) {
            r->state = P2_UNKNOWN; r->high_q = P2_Q; continue;
        }
        r->saturated = (uint8_t)(m->counts[i].good == UINT16_MAX || m->counts[i].bad == UINT16_MAX);
        if (r->saturated) { r->state = P2_UNKNOWN; r->high_q = P2_Q; continue; }
        if (support < m->cfg.min_support) { r->state = P2_UNKNOWN; continue; }
        uint64_t s = g + b;
        uint32_t mean = (uint32_t)((b * P2_Q + s / 2u) / s);
        uint64_t numerator = g * b * P2_Q;
        uint64_t denominator = s * s * (s + 1u);
        uint64_t variance_q = (numerator + denominator - 1u) / denominator;
        uint64_t ratio_n = family > m->cfg.family_alpha_ppm ? family - m->cfg.family_alpha_ppm : 1u;
        uint64_t base = variance_q * P2_Q;
        uint64_t limit = ((uint64_t)P2_Q * P2_Q * m->cfg.family_alpha_ppm) / ratio_n;
        uint32_t radius = base > limit ? P2_Q : sqrt_ceil((base * ratio_n + m->cfg.family_alpha_ppm - 1u) / m->cfg.family_alpha_ppm);
        r->low_q = mean > radius ? mean - radius : 0u;
        r->high_q = mean + radius < P2_Q ? mean + radius : P2_Q;
        if (r->high_q <= m->cfg.tolerance_q) r->state = P2_ASSOCIATION;
        else if (r->low_q > m->cfg.tolerance_q) r->state = P2_NO_RELATION;
        else r->state = P2_UNKNOWN;
    }
    retain(m->cfg, m->rule_n, m->results, m->retained, &m->retained_n,
           &m->qualifying_n, &m->dropped_n);
}

void p2_beta_init(p2_beta *m, const p2_config *c)
{
    if (!m) return;
    memset(m, 0, sizeof(*m));
    if (!p2_config_valid(c)) return;
    m->cfg = *c; m->rule_n = make_keys(c->features, m->keys);
    classify_beta(m);
}

int p2_beta_observe(p2_beta *m, uint8_t value, uint8_t known)
{
    if (!m || !p2_config_valid(&m->cfg) || !valid_observation(&m->cfg, value, known)) return 0;
    for (uint8_t i = 0; i < m->cfg.features; ++i) if ((known >> i) & 1u) {
        if (m->feature_known[i] < UINT16_MAX) ++m->feature_known[i];
        if (((value >> i) & 1u) && m->feature_on[i] < UINT16_MAX) ++m->feature_on[i];
    }
    for (uint16_t i = 0; i < m->rule_n; ++i) {
        p2_count delta = {0u, 0u}; count_one(&m->keys[i], &delta, value, known, 1);
        if (delta.good && m->counts[i].good < UINT16_MAX) ++m->counts[i].good;
        if (delta.bad && m->counts[i].bad < UINT16_MAX) ++m->counts[i].bad;
    }
    classify_beta(m); return 1;
}

int p2_rule_violated(const p2_key *k, uint8_t value)
{
    if (!k || k->i >= P2_FEATURES || k->j >= P2_FEATURES || k->i == k->j ||
        (k->kind != P2_IMPLICATION && k->kind != P2_EXCLUSION)) return 0;
    uint8_t bi = (uint8_t)(1u << k->i), bj = (uint8_t)(1u << k->j);
    return k->kind == P2_IMPLICATION ? ((value & bi) != 0u && (value & bj) == 0u)
                                      : ((value & (uint8_t)(bi | bj)) == (uint8_t)(bi | bj));
}

uint32_t p2_alarm_count(const p2_result *results, const uint8_t *retained,
                        uint16_t retained_n, uint8_t value, uint8_t known,
                        uint32_t *checked)
{
    uint32_t alarms = 0u;
    if (!checked) return 0u;
    *checked = 0u;
    if (retained_n > P2_MAX_RULES || ((!results || !retained) && retained_n != 0u)) return 0u;
    for (uint16_t i = 0; i < retained_n; ++i) {
        if (retained[i] >= P2_MAX_RULES) continue;
        const p2_result *r = &results[retained[i]];
        uint8_t needed = (uint8_t)((1u << r->key.i) | (1u << r->key.j));
        if ((known & needed) != needed) continue;
        ++*checked; alarms += (uint32_t)p2_rule_violated(&r->key, value);
    }
    return alarms;
}

uint32_t p2_unknown_count(const p2_result *results, uint16_t n)
{
    if (!results) return 0u;
    if (n > P2_MAX_RULES) n = P2_MAX_RULES;
    uint32_t count = 0u;
    for (uint16_t i = 0; i < n; ++i) count += (uint32_t)(results[i].state == P2_UNKNOWN);
    return count;
}
