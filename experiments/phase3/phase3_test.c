#include "phase3.h"
#include <assert.h>
#include <limits.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

static uint32_t rng_next(uint32_t *x){*x^=*x<<13;*x^=*x>>17;*x^=*x<<5;return *x;}

int main(void)
{
    p3_adaptive a; p3_adaptive_config ac={100000u,990000u,20u,512u};
    assert(p3_adaptive_init(&a,&ac));
    for(unsigned i=0;i<2000u;i++)assert(p3_adaptive_observe(&a,(i%100u)?3u:1u,3u));
    assert(a.result.state==P3_ASSOCIATION);
    p3_adaptive prior=a;
    assert(!p3_adaptive_observe(&a,4u,4u));
    assert(memcmp(&a,&prior,sizeof(a))==0);
    for(unsigned i=0;i<2000u;i++)assert(p3_adaptive_observe(&a,1u,3u));
    assert(a.result.state!=P3_ASSOCIATION);
    p3_seq_config sc={20000u,250000u,10000u,100000u,64u,2000u};p3_sequential s;
    assert(p3_sequential_init(&s,&sc));
    for(unsigned i=0;i<10000u;i++)assert(p3_sequential_observe(&s,(i%50u)?3u:1u,3u));
    assert(!s.alarmed);
    for(unsigned i=0;i<100u&&!s.alarmed;i++)assert(p3_sequential_observe(&s,1u,3u));
    assert(s.alarmed&&s.alarms==1u);
    assert(p3_sequential_observe(&s,0u,3u)&&s.last_decision==P3_SEQ_CONTINUE&&s.alarmed);
    assert(p3_sequential_observe(&s,0u,1u)&&s.last_decision==P3_SEQ_CONTINUE&&s.alarmed);
    assert(!p3_sequential_observe(&s,0u,4u));
    p3_seq_config threshold_edge={1000u,999000u,999999u,1u,1u,1u};
    assert(p3_sequential_init(&s,&threshold_edge));
    assert(p3_sequential_observe(&s,1u,3u));
    assert(s.last_decision==P3_SEQ_ALARM&&s.alarmed);
    p3_rare_config rc={100000u,10000u,20u,2000u};p3_rare r;
    assert(p3_rare_init(&r,&rc));
    for(unsigned i=0;i<100000u;i++)assert(p3_rare_observe(&r,(i%100u)==0u?3u:0u,3u));
    assert(r.antecedent==1000u&&r.result.state==P3_ASSOCIATION);
    p3_adaptive_config inclusive_a={1000000u,500000u,1u,2u};
    assert(p3_adaptive_init(&a,&inclusive_a)&&p3_adaptive_observe(&a,1u,3u));
    assert(a.result.state==P3_ASSOCIATION);
    p3_adaptive_config support_a={1000000u,500000u,2u,2u};
    assert(p3_adaptive_init(&a,&support_a));
    assert(p3_adaptive_observe(&a,1u,3u)&&a.result.state==P3_UNKNOWN);
    for(unsigned i=0;i<16u;i++)assert(p3_adaptive_observe(&a,1u,3u));
    assert(a.result.state==P3_ASSOCIATION);
    p3_rare_config inclusive_c={1000000u,500000u,1u,2u};
    assert(p3_rare_init(&r,&inclusive_c)&&p3_rare_observe(&r,1u,3u));
    assert(r.result.state==P3_ASSOCIATION);
    p3_rare_config support_c={1000000u,500000u,2u,4u};
    assert(p3_rare_init(&r,&support_c));
    assert(p3_rare_observe(&r,1u,3u)&&r.result.state==P3_UNKNOWN);
    assert(p3_rare_observe(&r,1u,3u)&&r.result.state==P3_ASSOCIATION);
    rc.count_limit=0u;assert(!p3_rare_init(&r,&rc));
    assert(sizeof(a)<400u&&sizeof(s)<=80u&&sizeof(r)<64u);
    for(uint32_t seed=1u;seed<=10u;seed++){
        uint32_t rng=UINT32_C(0x9e3779b9)*seed; p3_adaptive x,y; p3_sequential q; p3_rare z;
        ac.window=128u;assert(p3_adaptive_init(&x,&ac)&&p3_adaptive_init(&y,&ac));
        assert(p3_sequential_init(&q,&sc));rc.count_limit=50000u;assert(p3_rare_init(&z,&rc));
        uint64_t eg=0,eb=0,ea=0;uint32_t zg=0,zb=0,za=0;long double score=0.0L;int ref_alarm=0;
        uint32_t local_alpha=(uint32_t)(((uint64_t)sc.alpha_ppm*(1000000u-sc.beta_ppm)/1000000u)/sc.max_episodes);
        long double threshold=logl((long double)(1000000u-sc.beta_ppm)/local_alpha);
        long double lower=logl((long double)sc.beta_ppm/(1000000u-local_alpha));
        uint32_t epoch_n=0;
        for(uint32_t i=0;i<5000u;i++){
            uint8_t known=(uint8_t)((i%29u)==0u?1u:3u),value=(uint8_t)rng_next(&rng)&known;
            assert(p3_adaptive_observe(&x,value,known)&&p3_adaptive_observe(&y,value,known));
            assert(memcmp(&x,&y,sizeof(x))==0);
            eg-=eg/ac.window;eb-=eb/ac.window;ea-=ea/ac.window;
            if((known&3u)==3u&&(value&1u)){ea+=256u;if(value&2u)eg+=256u;else eb+=256u;}
            assert(x.good_q8==eg&&x.bad_q8==eb&&x.antecedent_q8==ea);
            assert(p3_rare_observe(&z,value,known));
            if((known&3u)==3u&&(value&1u)&&za<rc.count_limit){++za;if(value&2u)++zg;else ++zb;}
            assert(z.antecedent==za&&z.good==zg&&z.bad==zb);
            if((known&3u)==3u&&(value&1u)){
                score+=(value&2u)?logl((long double)(1000000u-sc.fault_bad_ppm)/(1000000u-sc.normal_bad_ppm)):
                                  logl((long double)sc.fault_bad_ppm/sc.normal_bad_ppm);
                ++epoch_n;
                if(score>=threshold){ref_alarm=1;score=0;epoch_n=0;}
                else if(score<=lower||epoch_n>=sc.episode_antecedents){score=0;epoch_n=0;}
            }
            assert(p3_sequential_observe(&q,value,known));
            assert(q.alarmed==ref_alarm);
            int64_t reference_q16=(int64_t)llroundl(score*65536.0L);
            assert(llabs(q.score_q16-reference_q16)<512);
            if(q.alarmed)assert(ref_alarm);
        }
        assert(q.alarmed==ref_alarm);
    }
    p3_rare_config cap={100000u,10000u,1u,2u};assert(p3_rare_init(&r,&cap));
    assert(p3_rare_observe(&r,1u,3u)&&p3_rare_observe(&r,1u,3u));
    assert(p3_rare_observe(&r,1u,3u)&&r.saturated&&r.result.state==P3_UNKNOWN);
    p3_adaptive_config invalid={1000001u,990000u,1u,512u};assert(!p3_adaptive_init(&a,&invalid));
    p3_seq_config invalid_seq={20000u,10000u,10000u,100000u,64u,2000u};assert(!p3_sequential_init(&s,&invalid_seq));
    p3_sequential sentinel;memset(&sentinel,0xa5,sizeof(sentinel));s=sentinel;
    p3_seq_config zero_local_alpha={20000u,250000u,100u,100000u,64u,2000u};
    assert(!p3_sequential_init(&s,&zero_local_alpha));
    assert(memcmp(&s,&sentinel,sizeof(s))==0);
    p3_seq_config short_seq={20000u,250000u,10000u,100000u,1u,1u};assert(p3_sequential_init(&s,&short_seq));
    assert(p3_sequential_observe(&s,1u,3u));assert(s.exhausted);
    assert(!p3_sequential_observe(&s,1u,3u));
    p3_adaptive corrupt_a=a,copy_a;corrupt_a.good_q8=UINT32_MAX;copy_a=corrupt_a;
    assert(!p3_adaptive_observe(&corrupt_a,0u,3u)&&memcmp(&corrupt_a,&copy_a,sizeof(corrupt_a))==0);
    p3_sequential corrupt_s=s,copy_s;corrupt_s.score_q16=INT64_MAX;copy_s=corrupt_s;
    assert(!p3_sequential_observe(&corrupt_s,0u,3u)&&memcmp(&corrupt_s,&copy_s,sizeof(corrupt_s))==0);
    p3_rare corrupt_r=r,copy_r;corrupt_r.good=1u;corrupt_r.bad=1u;corrupt_r.antecedent=0u;copy_r=corrupt_r;
    assert(!p3_rare_observe(&corrupt_r,0u,3u)&&memcmp(&corrupt_r,&copy_r,sizeof(corrupt_r))==0);
    return 0;
}
