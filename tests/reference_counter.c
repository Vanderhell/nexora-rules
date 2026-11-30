#include "reference_counter.h"
#include <string.h>
void ref_count(uint32_t n,const uint64_t*m,uint32_t t,uint32_t o[64],uint32_t p[64][64]){memset(o,0,64*sizeof(uint32_t));memset(p,0,64*64*sizeof(uint32_t));for(uint32_t k=0;k<t;k++)for(uint32_t i=0;i<n;i++)if((m[k]>>i)&1u){o[i]++;for(uint32_t j=0;j<n;j++)if(i!=j&&((m[k]>>j)&1u))p[i][j]++;}}
