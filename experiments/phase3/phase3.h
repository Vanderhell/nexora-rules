#ifndef CE006_PHASE3_H
#define CE006_PHASE3_H

#include <stddef.h>
#include <stdint.h>

/* Experimental, single nominated implication 0 -> 1. Q16 probabilities. */
typedef enum { P3_UNKNOWN=0, P3_ASSOCIATION=1, P3_NOT_ASSOCIATED=2 } p3_state;
typedef struct { uint16_t good, bad, effective_n; uint32_t risk_low_ppm, risk_high_ppm; uint8_t state, saturated; } p3_result;
typedef struct {
    uint32_t tolerance_ppm, confidence_ppm, min_support, window;
} p3_adaptive_config;
typedef struct {
    p3_adaptive_config cfg;
    uint32_t good_q8, bad_q8, antecedent_q8;
    p3_result result;
} p3_adaptive;
typedef struct {
    uint32_t normal_bad_ppm, fault_bad_ppm, alpha_ppm, beta_ppm;
    uint32_t episode_antecedents, max_episodes;
} p3_seq_config;
typedef enum { P3_SEQ_CONTINUE=0, P3_SEQ_ACCEPT_NORMAL=1, P3_SEQ_ALARM=2, P3_SEQ_UNKNOWN=3 } p3_seq_decision;
typedef struct {
    p3_seq_config cfg;
    int64_t score_q16;
    int32_t threshold_q16, lower_q16;
    uint32_t alarms, normal_decisions, unknown_decisions, observations, episode_count, episodes_done;
    uint8_t alarmed, saturated, exhausted, last_decision;
} p3_sequential;
typedef struct {
    uint32_t tolerance_ppm, family_alpha_ppm, min_support;
    uint16_t count_limit;
} p3_rare_config;
typedef struct {
    p3_rare_config cfg;
    uint16_t good, bad, antecedent, effective_n;
    p3_result result;
    uint8_t saturated;
} p3_rare;

int p3_adaptive_init(p3_adaptive *m, const p3_adaptive_config *cfg);
int p3_adaptive_observe(p3_adaptive *m, uint8_t value, uint8_t known);
int p3_sequential_init(p3_sequential *m, const p3_seq_config *cfg);
int p3_sequential_observe(p3_sequential *m, uint8_t value, uint8_t known);
int p3_rare_init(p3_rare *m, const p3_rare_config *cfg);
int p3_rare_observe(p3_rare *m, uint8_t value, uint8_t known);

#endif
