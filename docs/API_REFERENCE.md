<!-- SPDX-License-Identifier: Apache-2.0 -->

# API reference — nexora-rules

Exact declarations below are reproduced from public headers; headers are canonical. Existing C symbols are retained.

## constraint_engine.h

`include/constraint_engine.h` is canonical.

```c
#ifndef CONSTRAINT_ENGINE_H
#define CONSTRAINT_ENGINE_H
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define CE_MAX_FEATURES 64u
#define CE_MAX_RULES 512u
#define CE_CONTEXT_BYTES 256u

typedef enum { CE_OK=0, CE_INVALID_ARGUMENT, CE_INVALID_CONFIG, CE_SIZE_ERROR, CE_ALIGNMENT_ERROR, CE_BAD_PHASE, CE_SAMPLE_LIMIT, CE_BUFFER_TOO_SMALL, CE_INDEX_OUT_OF_RANGE, CE_CORRUPT_SNAPSHOT, CE_INCOMPATIBLE_SNAPSHOT, CE_OVERFLOW } ce_status;
typedef enum { CE_PHASE_INVALID=0, CE_PHASE_LEARNING=1, CE_PHASE_FROZEN=2 } ce_phase;
typedef enum { CE_RULE_IMPLICATION=1, CE_RULE_EXCLUSION=2 } ce_rule_kind;
typedef struct { uint32_t feature_count, max_training_samples, min_support, max_rules; uint32_t max_violation_num, max_violation_den, max_cooccur_num, max_cooccur_den; } ce_config;
typedef struct { ce_rule_kind kind; uint32_t i,j,support,violations; } ce_rule;
typedef struct { uint32_t feature_count; uint32_t total_samples; uint32_t occurrences[CE_MAX_FEATURES]; uint32_t pair_occurrences[CE_MAX_FEATURES][CE_MAX_FEATURES]; } ce_counts;
typedef struct { ce_phase phase; uint32_t total_samples, qualifying_count, retained_count, dropped_count; } ce_stats_t;
typedef union { uint64_t _alignment; unsigned char _opaque[CE_CONTEXT_BYTES]; } ce_context;

ce_status ce_memory_requirements(const ce_config *config, size_t *bytes, size_t *alignment);
ce_status ce_init(ce_context *ctx, void *arena, size_t bytes, const ce_config *config);
ce_status ce_begin_learning(ce_context *ctx);
ce_status ce_learn(ce_context *ctx, uint64_t mask);
ce_status ce_finalize_learning(ce_context *ctx);
ce_status ce_rule_count(const ce_context *ctx, uint32_t *count);
ce_status ce_get_rule(const ce_context *ctx, uint32_t index, ce_rule *rule);
ce_status ce_check(const ce_context *ctx, uint64_t mask, ce_rule *output, size_t capacity, size_t *written, size_t *total_violations);
ce_status ce_check_one(const ce_context *ctx, uint64_t mask, uint32_t rule_id, int *is_violated);
ce_status ce_get_counts(const ce_context *ctx, ce_counts *counts);
ce_status ce_stats(const ce_context *ctx, ce_stats_t *stats);
ce_status ce_reset(ce_context *ctx);
ce_status ce_export_size(const ce_context *ctx, size_t *bytes);
ce_status ce_export(const ce_context *ctx, void *output, size_t capacity, size_t *written);
ce_status ce_import(ce_context *ctx, const void *input, size_t bytes);

#ifdef __cplusplus
}
#endif
#endif

```
