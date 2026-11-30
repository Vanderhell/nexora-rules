/* Synthetic interlock-state masks; this only monitors learned associations. */
#include "constraint_engine.h"
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>

int main(void) {
    ce_context context;
    union { max_align_t align; unsigned char bytes[65536]; } arena;
    const ce_config config = {8u, 64u, 4u, 24u, 1u, 20u, 1u, 8u};
    const uint64_t samples[] = {3u, 3u, 7u, 3u, 7u, 3u, 1u, 3u};
    ce_rule found[24];
    size_t need, alignment, written, total;
    if (ce_memory_requirements(&config, &need, &alignment) != CE_OK ||
        need > sizeof arena.bytes || (uintptr_t)arena.bytes % alignment != 0u) return 1;
    if (ce_init(&context, arena.bytes, sizeof arena.bytes, &config) != CE_OK ||
        ce_begin_learning(&context) != CE_OK) return 2;
    for (size_t i = 0; i < sizeof samples / sizeof samples[0]; ++i)
        if (ce_learn(&context, samples[i]) != CE_OK) return 3;
    if (ce_finalize_learning(&context) != CE_OK) return 4;
    if (ce_check(&context, 1u, found, 24u, &written, &total) != CE_OK) return 5;
    printf("synthetic monitor: %zu retained-rule violations; association is not causation\n", total);
    return 0;
}
