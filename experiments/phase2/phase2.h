#ifndef CE006_PHASE2_H
#define CE006_PHASE2_H

#include <stddef.h>
#include <stdint.h>

#define P2_FEATURES 8u
#define P2_MAX_RULES 84u
#define P2_MAX_WINDOW 8192u
#define P2_Q 1000000u

typedef enum { P2_IMPLICATION = 1, P2_EXCLUSION = 2 } p2_kind;
typedef enum { P2_NO_RELATION = 0, P2_ASSOCIATION = 1, P2_UNKNOWN = 2 } p2_state;
typedef struct { uint8_t kind, i, j; } p2_key;
typedef struct {
    p2_key key;
    p2_state state;
    uint32_t support, bad, low_q, high_q;
    uint8_t saturated;
} p2_result;
typedef struct {
    uint8_t features;
    uint32_t min_support;
    uint32_t tolerance_q;
    uint32_t family_alpha_ppm;
    uint16_t capacity;
    uint16_t window;
} p2_config;
typedef struct { uint32_t good, bad; } p2_count;
typedef struct {
    p2_config cfg;
    uint16_t rule_n, retained_n, qualifying_n, dropped_n;
    p2_key keys[P2_MAX_RULES];
    p2_count counts[P2_MAX_RULES];
    uint32_t feature_known[P2_FEATURES], feature_on[P2_FEATURES];
    p2_result results[P2_MAX_RULES];
    uint8_t retained[P2_MAX_RULES];
} p2_evidence;
typedef struct { uint8_t value, known; } p2_observation;
typedef struct {
    p2_config cfg;
    uint16_t rule_n, retained_n, qualifying_n, dropped_n, used, head;
    p2_key keys[P2_MAX_RULES];
    p2_count counts[P2_MAX_RULES];
    uint16_t feature_known[P2_FEATURES], feature_on[P2_FEATURES];
    p2_result results[P2_MAX_RULES];
    uint8_t retained[P2_MAX_RULES];
    p2_observation history[P2_MAX_WINDOW];
} p2_windowed;
typedef struct { uint16_t good, bad; } p2_beta_count;
typedef struct {
    p2_config cfg;
    uint16_t rule_n, retained_n, qualifying_n, dropped_n;
    p2_key keys[P2_MAX_RULES];
    p2_beta_count counts[P2_MAX_RULES];
    uint16_t feature_known[P2_FEATURES], feature_on[P2_FEATURES];
    p2_result results[P2_MAX_RULES];
    uint8_t retained[P2_MAX_RULES];
} p2_beta;

int p2_config_valid(const p2_config *cfg);
void p2_evidence_init(p2_evidence *model, const p2_config *cfg);
int p2_evidence_observe(p2_evidence *model, uint8_t value, uint8_t known);
void p2_evidence_classify(p2_evidence *model);
void p2_windowed_init(p2_windowed *model, const p2_config *cfg);
int p2_windowed_observe(p2_windowed *model, uint8_t value, uint8_t known);
void p2_beta_init(p2_beta *model, const p2_config *cfg);
int p2_beta_observe(p2_beta *model, uint8_t value, uint8_t known);
uint32_t p2_alarm_count(const p2_result *results, const uint8_t *retained,
                        uint16_t retained_n, uint8_t value, uint8_t known,
                        uint32_t *checked);
uint32_t p2_unknown_count(const p2_result *results, uint16_t rule_n);
int p2_rule_violated(const p2_key *key, uint8_t value);

#endif
