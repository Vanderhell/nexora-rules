#ifndef CE_REFERENCE_COUNTER_H
#define CE_REFERENCE_COUNTER_H
#include <stdint.h>
void ref_count(uint32_t n,const uint64_t *masks,uint32_t t,uint32_t occ[64],uint32_t pairs[64][64]);
#endif
