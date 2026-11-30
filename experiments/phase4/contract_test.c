#include "phase3.h"
#include <assert.h>
#include <limits.h>
#include <string.h>

#ifdef NDEBUG
#undef assert
#define assert(condition) do { if (!(condition)) return __LINE__; } while (0)
#endif

int main(void)
{
    p3_seq_config c={20000u,250000u,10000u,100000u,64u,2000u};
    p3_sequential m, before;
    assert(p3_sequential_init(&m,&c));
    assert(m.threshold_q16>0 && m.lower_q16<0);
    assert(p3_sequential_observe(&m,0u,3u));
    assert(m.last_decision==P3_SEQ_CONTINUE && m.observations==1u && m.episode_count==0u);
    assert(p3_sequential_observe(&m,1u,1u));
    assert(m.last_decision==P3_SEQ_CONTINUE && m.observations==2u && m.episode_count==0u);
    for(unsigned i=0;i<10000u && !m.alarmed;i++) assert(p3_sequential_observe(&m,1u,3u));
    assert(m.alarmed && m.last_decision==P3_SEQ_ALARM);
    assert(p3_sequential_observe(&m,0u,3u));
    assert(m.alarmed && m.last_decision==P3_SEQ_CONTINUE && m.episodes_done==1u);
    c=(p3_seq_config){100000u,110000u,100000u,500000u,1u,1u};
    assert(p3_sequential_init(&m,&c));
    assert(p3_sequential_observe(&m,1u,3u));
    assert(m.exhausted && m.last_decision==P3_SEQ_UNKNOWN && m.unknown_decisions==1u);
    before=m;
    assert(!p3_sequential_observe(&m,1u,3u));
    assert(memcmp(&m,&before,sizeof(m))==0);
    c=(p3_seq_config){20000u,250000u,10000u,100000u,64u,2000u};
    assert(p3_sequential_init(&m,&c));m.observations=UINT32_MAX;
    assert(p3_sequential_observe(&m,0u,0u));
    assert(m.observations==UINT32_MAX && m.saturated);
    before=m;
    assert(!p3_sequential_observe(&m,4u,4u));
    assert(memcmp(&m,&before,sizeof(m))==0);
    assert(sizeof(m)<=80u);
    return 0;
}
