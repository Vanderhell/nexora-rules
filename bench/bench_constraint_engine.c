#include "constraint_engine.h"
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

#define TRAINING_SAMPLES 100000u
#define CHECK_SAMPLES 100000u

static uint32_t next_random(uint32_t *state)
{
    uint32_t x = *state;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    *state = x;
    return x;
}

static uint64_t now_ns(void)
{
    struct timespec value;
    if (timespec_get(&value, TIME_UTC) != TIME_UTC) return 0u;
    return (uint64_t)value.tv_sec * UINT64_C(1000000000) + (uint64_t)value.tv_nsec;
}

int main(void)
{
    const ce_config config = {64u, TRAINING_SAMPLES, 100u, CE_MAX_RULES, 1u, 100u, 1u, 100u};
    size_t arena_bytes = 0u;
    size_t alignment = 0u;
    if (ce_memory_requirements(&config, &arena_bytes, &alignment) != CE_OK) return 1;
    void *arena = malloc(arena_bytes + alignment);
    if (arena == NULL) return 1;
    ce_context model;
    if (ce_init(&model, arena, arena_bytes, &config) != CE_OK) {
        free(arena);
        return 1;
    }

    uint32_t random_state = UINT32_C(0x6d2b79f5);
    uint64_t begin = now_ns();
    for (uint32_t i = 0; i < TRAINING_SAMPLES; ++i) {
        if (ce_learn(&model, UINT64_MAX) != CE_OK) {
            free(arena);
            return 1;
        }
    }
    uint64_t learned = now_ns();
    if (ce_finalize_learning(&model) != CE_OK) {
        free(arena);
        return 1;
    }
    uint64_t finalized = now_ns();

    ce_rule violations[CE_MAX_RULES];
    random_state = UINT32_C(0xa341316c);
    for (uint32_t i = 0; i < CHECK_SAMPLES; ++i) {
        uint64_t mask = ((uint64_t)next_random(&random_state) << 32) | next_random(&random_state);
        size_t written = 0u;
        size_t total = 0u;
        if (ce_check(&model, mask, violations, CE_MAX_RULES, &written, &total) != CE_OK || written != total) {
            free(arena);
            return 1;
        }
    }
    uint64_t checked = now_ns();

    size_t snapshot_bytes = 0u;
    size_t written = 0u;
    if (ce_export_size(&model, &snapshot_bytes) != CE_OK) {
        free(arena);
        return 1;
    }
    void *snapshot = malloc(snapshot_bytes);
    void *import_arena = malloc(arena_bytes + alignment);
    if (snapshot == NULL || import_arena == NULL) {
        free(import_arena);
        free(snapshot);
        free(arena);
        return 1;
    }
    uint64_t export_begin = now_ns();
    if (ce_export(&model, snapshot, snapshot_bytes, &written) != CE_OK || written != snapshot_bytes) {
        free(import_arena);
        free(snapshot);
        free(arena);
        return 1;
    }
    uint64_t exported = now_ns();
    ce_context imported;
    if (ce_init(&imported, import_arena, arena_bytes, &config) != CE_OK ||
        ce_import(&imported, snapshot, snapshot_bytes) != CE_OK) {
        free(import_arena);
        free(snapshot);
        free(arena);
        return 1;
    }
    uint64_t imported_at = now_ns();
    uint32_t rule_count = 0u;
    if (ce_rule_count(&model, &rule_count) != CE_OK) {
        free(import_arena);
        free(snapshot);
        free(arena);
        return 1;
    }

    printf("timer=timespec_get_UTC dataset=all_on_candidate_stress seed=0xa341316c N=64 training=%u checks=%u arena_bytes=%zu alignment=%zu retained_rules=%" PRIu32 " snapshot_bytes=%zu\n",
           TRAINING_SAMPLES, CHECK_SAMPLES, arena_bytes, alignment, rule_count, snapshot_bytes);
    printf("learn_elapsed_s=%.6f ns_per_sample=%.1f finalize_elapsed_s=%.6f\n",
           (double)(learned - begin) / 1e9, (double)(learned - begin) / TRAINING_SAMPLES,
           (double)(finalized - learned) / 1e9);
    printf("check_elapsed_s=%.6f ns_per_check=%.1f export_elapsed_s=%.6f import_elapsed_s=%.6f\n",
           (double)(checked - finalized) / 1e9, (double)(checked - finalized) / CHECK_SAMPLES,
           (double)(exported - export_begin) / 1e9, (double)(imported_at - exported) / 1e9);

    free(import_arena);
    free(snapshot);
    free(arena);
    return 0;
}
