#include "constraint_engine.h"
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>

int main(void) {
    ce_context context;
    union { max_align_t align; unsigned char bytes[65536]; } arena;
    const ce_config config = {8u, 32u, 2u, 16u, 1u, 5u, 1u, 10u};
    size_t need, alignment, written, total;
    ce_rule violations[16];
    if (ce_memory_requirements(&config, &need, &alignment) != CE_OK ||
        need > sizeof arena.bytes || (uintptr_t)arena.bytes % alignment != 0u) return 1;
    if (ce_init(&context, arena.bytes, sizeof arena.bytes, &config) != CE_OK ||
        ce_begin_learning(&context) != CE_OK) return 2;
    if (ce_learn(&context, UINT64_C(0x03)) != CE_OK ||
        ce_learn(&context, UINT64_C(0x03)) != CE_OK ||
        ce_learn(&context, UINT64_C(0x01)) != CE_OK) return 3;
    if (ce_finalize_learning(&context) != CE_OK) return 4;
    if (ce_check(&context, UINT64_C(0x01), violations, 16u,
                 &written, &total) != CE_OK) return 5;
    printf("violations=%zu (learned associations are not causal claims)\n", total);
    return 0;
}
