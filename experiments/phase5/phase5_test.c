#include "phase5.h"
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>

static p5_config config(p5_kind k)
{
    p5_config c={8u,8u,3u,100000u,300000u,800000u,32u,50000u,200000u,k};
    return c;
}
static void feed(p5_monitor*m,uint8_t bad,unsigned n)
{ while(n--) assert(p5_observe(m,bad,1u)==P5_OK); }
static void lifecycle(p5_kind k)
{
    p5_monitor m; p5_config c=config(k); unsigned i;
    assert(p5_init(&m,&c)&&p5_is_valid(&m));
    assert(p5_start(&m)==P5_OK); assert(p5_start(&m)==P5_BAD_STATE);
    assert(p5_observe(&m,1u,0u)==P5_INVALID);
    for(i=0;i<7u;i++) assert(p5_observe(&m,0u,1u)==P5_OK);
    assert(m.state==P5_LEARNING);
    assert(p5_observe(&m,0u,0u)==P5_OK&&m.state==P5_INSUFFICIENT_EVIDENCE);
    assert(p5_observe(&m,0u,1u)==P5_OK&&m.state==P5_MONITORING);
    assert(p5_acknowledge(&m)==P5_BAD_STATE);
    feed(&m,1u,4u);
    assert(m.alarms>0u&&m.state==P5_ALARM);
    { uint32_t alarms=m.alarms; feed(&m,0u,20u); assert(m.state==P5_ALARM&&m.alarms==alarms); }
    assert(p5_acknowledge(&m)==P5_OK&&m.state==P5_RECOVERY);
    assert(p5_acknowledge(&m)==P5_BAD_STATE);
    assert(p5_observe(&m,1u,1u)==P5_OK&&m.state==P5_RECOVERY);
    feed(&m,0u,2u); assert(m.state==P5_RECOVERY);
    assert(p5_observe(&m,0u,0u)==P5_OK&&m.state==P5_INSUFFICIENT_EVIDENCE);
    assert(p5_observe(&m,0u,1u)==P5_OK&&m.state==P5_MONITORING);
    assert(m.recovered_episodes==1u&&p5_is_valid(&m));
    feed(&m,1u,4u); assert(m.state==P5_ALARM);
    assert(p5_acknowledge(&m)==P5_OK); feed(&m,0u,3u);
    assert(m.state==P5_MONITORING&&m.recovered_episodes==2u);
    assert(p5_reset(&m)==P5_OK&&m.state==P5_INITIALIZING&&m.observations==0u);
    assert(p5_start(&m)==P5_OK&&p5_is_valid(&m));
}
static void config_and_saturation(void)
{
    p5_monitor m,before; p5_config c=config(P5_REARMED_CUSUM),bad;
    assert(p5_init(&m,&c)); before=m; bad=c; bad.alarm_q=bad.suspect_q;
    assert(!p5_init(&m,&bad)&&memcmp(&m,&before,sizeof(m))==0);
    bad=c; bad.kind=(p5_kind)99; assert(!p5_init(&m,&bad)&&memcmp(&m,&before,sizeof(m))==0);
    m.observations=UINT64_MAX; m.transitions=UINT32_MAX; m.saturated=0u;
    assert(p5_start(&m)==P5_OK); assert(m.observations==UINT64_MAX&&m.saturated==1u);
    assert(p5_is_valid(&m)); m.score_q=UINT64_MAX; assert(!p5_is_valid(&m));
}
static uint32_t prng(uint32_t*x){*x^=*x<<13;*x^=*x>>17;*x^=*x<<5;return*x;}
static void differential_and_stress(void)
{
    p5_config c=config(P5_REARMED_CUSUM);p5_monitor a,b;uint32_t seed=UINT32_C(0x6d2b79f5);unsigned i;
    c.alarm_q=3000000u;c.suspect_q=2000000u;c.suspect_clear_q=500000u;
    assert(p5_init(&a,&c)&&p5_init(&b,&c));assert(p5_start(&a)==P5_OK&&p5_start(&b)==P5_OK);
    for(i=0;i<8u;i++){assert(p5_observe(&a,0u,1u)==P5_OK);assert(p5_observe(&b,0u,1u)==P5_OK);}
    assert(a.state==P5_MONITORING&&a.normal_ppm==0u);
    {uint64_t reference=0u;unsigned j;for(j=1;j<=3u;j++){
        reference+=1000000u;assert(p5_observe(&a,1u,1u)==P5_OK);
        assert(a.score_q==reference);
        assert(a.state==(j==1u?P5_MONITORING:j==2u?P5_SUSPECT:P5_ALARM));
    }}
    assert(p5_acknowledge(&a)==P5_OK);
    assert(p5_reset(&a)==P5_OK&&p5_start(&a)==P5_OK);
    assert(p5_reset(&b)==P5_OK&&p5_start(&b)==P5_OK);
    for(i=0;i<1000000u;i++){
        uint32_t r=prng(&seed);uint8_t known=(uint8_t)((r&31u)!=0u),bad=(uint8_t)((r&1023u)<23u);
        if(bad&&!known)bad=0u;
        assert(p5_observe(&a,bad,known)==P5_OK);
        assert(p5_observe(&b,bad,known)==P5_OK);
        assert(memcmp(&a,&b,sizeof(a))==0&&p5_is_valid(&a));
        if(a.state==P5_ALARM){assert(p5_acknowledge(&a)==P5_OK);assert(p5_acknowledge(&b)==P5_OK);}
    }
}
int main(void)
{
    lifecycle(P5_REARMED_CUSUM); lifecycle(P5_ADAPTIVE_EWMA); lifecycle(P5_DUAL_TIMESCALE);
    config_and_saturation(); differential_and_stress(); puts("phase5 lifecycle/differential stress: PASS"); return 0;
}
