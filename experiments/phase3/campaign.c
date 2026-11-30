#include "phase3.h"
#include "phase2.h"
#include "reference.h"
#include "constraint_engine.h"
#include <inttypes.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#define SEEDS 10u
#define Q 1000000u
typedef struct { uint32_t s; } rng;
static uint32_t rnd(rng *r){uint32_t x=r->s;x^=x<<13;x^=x>>17;x^=x<<5;return r->s=x;}
static int event(rng*r,uint32_t p){return rnd(r)%Q<p;}
static uint64_t ns(void){struct timespec t;if(timespec_get(&t,TIME_UTC)!=TIME_UTC)return 0;return(uint64_t)t.tv_sec*1000000000u+(uint64_t)t.tv_nsec;}
static uint8_t frame(rng*r,uint32_t badppm,int rare)
{
    if(rare&&!event(r,10000u))return 0u;
    uint8_t a=(uint8_t)event(r,rare?1000000u:500000u);
    uint8_t b=(uint8_t)(a^(uint8_t)event(r,badppm));return(uint8_t)(a|(b<<1));
}
static uint8_t fault_frame(rng*r,uint8_t *injected)
{
    uint8_t a=(uint8_t)event(r,500000u),bad=0u;*injected=0u;
    if(a){uint8_t ordinary=(uint8_t)event(r,20000u),extra=(uint8_t)event(r,230000u);
        bad=(uint8_t)(ordinary||extra);*injected=(uint8_t)(!ordinary&&extra);}
    uint8_t b=(uint8_t)(a&&!bad);return(uint8_t)(a|(b<<1));
}
typedef enum { REL_INDEPENDENT, REL_RARE, REL_COMMON } relation;
static uint8_t relation_frame(rng*r,relation d)
{
    if(d==REL_RARE)return frame(r,10000u,1);
    if(d==REL_COMMON){uint8_t z=(uint8_t)event(r,500000u),a=(uint8_t)(z^event(r,50000u)),b=(uint8_t)(z^event(r,50000u));return(uint8_t)(a|(b<<1));}
    return(uint8_t)(event(r,500000u)|(event(r,500000u)<<1));
}
static int performance_campaign(void)
{
    enum { N=50000u };static uint8_t observations[N];rng r={UINT32_C(0xdeadbeef)};
    for(uint32_t i=0;i<N;i++)observations[i]=frame(&r,20000u,0);
    p3_adaptive_config ac={100000u,990000u,30u,2048u};p3_seq_config sc={20000u,250000u,10000u,100000u,256u,2000u};
    p3_rare_config rc={100000u,10000u,30u,60000u};p3_adaptive a;p3_sequential s;p3_rare c;
    p2_config pc={8u,30u,100000u,10000u,P2_MAX_RULES,8192u};p2_evidence pa;p2_windowed pb;p2_beta beta;
    if(!p3_adaptive_init(&a,&ac)||!p3_sequential_init(&s,&sc)||!p3_rare_init(&c,&rc))return 0;
    p2_evidence_init(&pa,&pc);p2_windowed_init(&pb,&pc);p2_beta_init(&beta,&pc);
    uint64_t t=ns();for(uint32_t i=0;i<N;i++)(void)p3_adaptive_observe(&a,observations[i],3u);
    printf("performance model=A-decayed cpu_ns_per_observation=%.1f state_bytes=%u operations=%u\n",(double)(ns()-t)/N,(unsigned)sizeof(a),N);
    t=ns();for(uint32_t i=0;i<N;i++)(void)p3_sequential_observe(&s,observations[i],3u);
    printf("performance model=B-SPRT cpu_ns_per_observation=%.1f state_bytes=%u operations=%u\n",(double)(ns()-t)/N,(unsigned)sizeof(s),N);
    t=ns();for(uint32_t i=0;i<N;i++)(void)p3_rare_observe(&c,observations[i],3u);
    printf("performance model=C-rare cpu_ns_per_observation=%.1f state_bytes=%u operations=%u\n",(double)(ns()-t)/N,(unsigned)sizeof(c),N);
    t=ns();for(uint32_t i=0;i<N;i++){(void)p2_evidence_observe(&pa,observations[i],3u);}p2_evidence_classify(&pa);
    printf("performance model=P2-A cpu_ns_per_observation=%.1f state_bytes=%u operations=%u\n",(double)(ns()-t)/N,(unsigned)sizeof(pa),N);
    t=ns();for(uint32_t i=0;i<N;i++)(void)p2_windowed_observe(&pb,observations[i],3u);
    printf("performance model=P2-B cpu_ns_per_observation=%.1f state_bytes=%u operations=%u\n",(double)(ns()-t)/N,(unsigned)sizeof(pb),N);
    t=ns();for(uint32_t i=0;i<N;i++)(void)p2_beta_observe(&beta,observations[i],3u);
    printf("performance model=P2-C cpu_ns_per_observation=%.1f state_bytes=%u operations=%u\n",(double)(ns()-t)/N,(unsigned)sizeof(beta),N);
    return 1;
}
static int ce_has_forward(const ce_context*ctx)
{
    uint32_t n=0;if(ce_rule_count(ctx,&n)!=CE_OK)return 0;
    for(uint32_t i=0;i<n;i++){ce_rule x;if(ce_get_rule(ctx,i,&x)==CE_OK&&x.kind==CE_RULE_IMPLICATION&&x.i==0u&&x.j==1u)return 1;}
    return 0;
}
static int discovery_campaign(void)
{
    const char*datasets[]={"independent_negative","rare_1pct","hidden_common_cause"};
    const char*models[]={"A-decayed","B-SPRT-n/a","C-rare","P2-A","P2-B","P2-C","CE-006","dense","sparse"};
    double predicted[3][9]={{0}},fp[3][9]={{0}},semantic[3][9]={{0}},unknown[3][9]={{0}},alarms[3][9]={{0}},coverage[3][9]={{0}};
    for(uint32_t d=0;d<3;d++)for(uint32_t seed=0;seed<SEEDS;seed++){
        relation kind=d==0?REL_INDEPENDENT:(d==1?REL_RARE:REL_COMMON);
        rng tr={UINT32_C(0x13198a2e)^(d*UINT32_C(0x9e3779b9))^(seed*UINT32_C(0x85ebca6b))};
        p3_adaptive a;p3_adaptive_config ac={100000u,990000u,30u,65535u};
        p3_rare c;p3_rare_config rc={100000u,10000u,30u,60000u};
        p3_sequential seq;p3_seq_config sq={100000u,300000u,10000u,100000u,256u,2000u};
        p2_config pc={2u,30u,100000u,10000u,P2_MAX_RULES,8192u};p2_evidence pa;p2_windowed pb;p2_beta beta;
        if(!p3_adaptive_init(&a,&ac)||!p3_rare_init(&c,&rc)||!p3_sequential_init(&seq,&sq))return 0;
        p2_evidence_init(&pa,&pc);p2_windowed_init(&pb,&pc);p2_beta_init(&beta,&pc);
        uint32_t good=0,bad=0;static union{max_align_t align;unsigned char bytes[65536];}arena;
        ce_context ctx;ce_config cc={2u,100000u,30u,CE_MAX_RULES,1u,10u,1u,1000u};size_t need=0,alignment=0;
        if(ce_memory_requirements(&cc,&need,&alignment)!=CE_OK||need>sizeof(arena.bytes)||((uintptr_t)arena.bytes%alignment)!=0u||ce_init(&ctx,arena.bytes,sizeof(arena.bytes),&cc)!=CE_OK)return 0;
        for(uint32_t i=0;i<100000u;i++){
            uint8_t v=relation_frame(&tr,kind);if(v&1u){if(v&2u)good++;else bad++;}
            (void)p3_adaptive_observe(&a,v,3u);(void)p3_rare_observe(&c,v,3u);
            (void)p2_evidence_observe(&pa,v,3u);(void)p2_windowed_observe(&pb,v,3u);(void)p2_beta_observe(&beta,v,3u);
            if(ce_learn(&ctx,v)!=CE_OK)return 0;
        }
        p2_evidence_classify(&pa);if(ce_finalize_learning(&ctx)!=CE_OK)return 0;
        uint32_t exact=(uint32_t)(bad+good>=30u&&((uint64_t)bad*10u<=(uint64_t)(bad+good)));
        uint8_t pred[]={a.result.state==P3_ASSOCIATION,0u,c.result.state==P3_ASSOCIATION,
            pa.results[0].state==P2_ASSOCIATION,pb.results[0].state==P2_ASSOCIATION,
            beta.results[0].state==P2_ASSOCIATION,ce_has_forward(&ctx),exact,exact};
        uint8_t unk[]={a.result.state==P3_UNKNOWN,0u,c.result.state==P3_UNKNOWN,
            pa.results[0].state==P2_UNKNOWN,pb.results[0].state==P2_UNKNOWN,
            beta.results[0].state==P2_UNKNOWN,0u,0u,0u};
        uint32_t true_bad_ppm=d==0u?500000u:(d==1u?10000u:95000u);
        uint8_t cov[]={ (uint8_t)(a.result.risk_low_ppm<=true_bad_ppm&&true_bad_ppm<=a.result.risk_high_ppm),0u,
            (uint8_t)(c.result.risk_low_ppm<=true_bad_ppm&&true_bad_ppm<=c.result.risk_high_ppm),
            (uint8_t)(pa.results[0].low_q<=true_bad_ppm&&true_bad_ppm<=pa.results[0].high_q),0u,
            (uint8_t)(beta.results[0].low_q<=true_bad_ppm&&true_bad_ppm<=beta.results[0].high_q),0u,0u,0u};
        rng ev={UINT32_C(0xa4093822)^(d*UINT32_C(0x9e3779b9))^(seed*UINT32_C(0xc2b2ae35))};
        uint32_t hold_good=0,hold_bad=0;for(uint32_t i=0;i<20000u;i++){uint8_t v=relation_frame(&ev,kind);if(v&1u){if(v&2u)hold_good++;else hold_bad++;}}
        uint32_t heldtruth=(uint32_t)(hold_good+hold_bad>=30u&&((uint64_t)hold_bad*10u<=(uint64_t)(hold_good+hold_bad)));
        for(uint32_t m=0;m<9;m++){predicted[d][m]+=pred[m];unknown[d][m]+=unk[m];fp[d][m]+=(uint32_t)(pred[m]&&!heldtruth);semantic[d][m]+=(uint32_t)(pred[m]&&d==2u);coverage[d][m]+=cov[m];}
        /* Count realized normal exception alarms on held-out data. */
        for(uint32_t i=0;i<20000u;i++){
            uint8_t v=relation_frame(&ev,kind),violation=(uint8_t)((v&3u)==1u);
            if(pred[0]&&violation)alarms[d][0]++;
            if(pred[2]&&violation)alarms[d][2]++;
            for(uint32_t m=3;m<9;m++)if(pred[m]&&violation)alarms[d][m]++;
        }
    }
    for(uint32_t d=0;d<3;d++)for(uint32_t m=0;m<9;m++){
        double discoveries=predicted[d][m],false_discoveries=fp[d][m];
        printf("discovery dataset=%s model=%s discovered=%u_of_10 precision=%.3f fdr=%.3f semantic_false_per10=%.2f unknown_pct=%.2f interval_coverage_pct=%.2f heldout_alarms_per10000=%.2f\n",
            datasets[d],models[m],(unsigned)discoveries,discoveries?1.0-false_discoveries/discoveries:0.0,
            discoveries?false_discoveries/discoveries:0.0,semantic[d][m],unknown[d][m]*10.0,coverage[d][m]*10.0,alarms[d][m]*0.05);
    }
    return 1;
}
static void print_result(const char*work,const char*name,double fpr,double miss,
                         double delay,double unknown,uint32_t bytes)
{
    printf("result workload=%s model=%s false_alarms_per_10000=%.2f missed_fault_pct=%.2f detection_delay=%.1f unknown_pct=%.2f state_bytes=%u seeds=10\n",
           work,name,fpr,miss,delay,unknown,bytes);
}
static int stable_and_drift(void)
{
    double fa[6]={0},miss[6]={0},delay[6]={0},unk[6]={0};
    const uint32_t normal=20000u, fault=5000u;
    for(uint32_t seed=0;seed<SEEDS;seed++){
        rng r={UINT32_C(0x7f4a7c15)^(seed*UINT32_C(0x9e3779b9))};
        p3_adaptive a; p3_adaptive_config ac={100000u,990000u,30u,2048u};
        p3_sequential b; p3_seq_config bc={20000u,250000u,10000u,100000u,256u,2000u};
        p3_rare c; p3_rare_config cc={100000u,10000u,30u,60000u};
        p2_config pc={8u,30u,100000u,10000u,P2_MAX_RULES,8192u};
        p2_evidence pa; p2_windowed pb;
        if(!p3_adaptive_init(&a,&ac)||!p3_sequential_init(&b,&bc)||!p3_rare_init(&c,&cc))return 0;
        p2_evidence_init(&pa,&pc);p2_windowed_init(&pb,&pc);
        for(uint32_t i=0;i<6000u;i++){
            uint8_t v=frame(&r,20000u,0);
            (void)p3_adaptive_observe(&a,v,3u);(void)p3_sequential_observe(&b,v,3u);(void)p3_rare_observe(&c,v,3u);
            (void)p2_evidence_observe(&pa,v,3u);(void)p2_windowed_observe(&pb,v,3u);
        }
        p2_evidence_classify(&pa);
        uint32_t aunknown=0, drift_a=0,drift_b=0,drift_c=0,drift_pa=0,drift_pb=0,drift_threshold=0,fault_n=0,threshold_streak=0,threshold_alarm=0;
        uint32_t first_b=0,first_a=0,first_pb=0,first_threshold=0;
        for(uint32_t i=0;i<normal;i++){
            uint8_t v=frame(&r,20000u,0), bad=(uint8_t)((v&3u)==1u);
            if(a.result.state==P3_ASSOCIATION&&bad)fa[0]++;
            if(c.result.state==P3_ASSOCIATION&&bad)fa[2]++;
            if(pa.results[0].state==P2_ASSOCIATION&&bad)fa[3]++;
            if(pb.results[0].state==P2_ASSOCIATION&&bad)fa[4]++;
            if(bad){if(threshold_streak<3u)++threshold_streak;}else threshold_streak=0u;
            if(threshold_streak>=3u&&!threshold_alarm){fa[5]++;threshold_alarm=1u;}
            (void)p3_adaptive_observe(&a,v,3u);(void)p3_sequential_observe(&b,v,3u);(void)p3_rare_observe(&c,v,3u);(void)p2_windowed_observe(&pb,v,3u);
            aunknown+=(uint32_t)(a.result.state==P3_UNKNOWN);
        }
        fa[1]+=b.alarms;
        /* Evaluate fault detection independently after the false-alarm exposure. */
        if(!p3_sequential_init(&b,&bc))return 0;
        threshold_streak=threshold_alarm=0u;
        for(uint32_t i=0;i<fault;i++){
            uint8_t injected=0u,v=fault_frame(&r,&injected),bad=(uint8_t)((v&3u)==1u);
            fault_n+=injected;
            if(injected&&a.result.state==P3_ASSOCIATION&&bad)drift_a++;
            if(injected&&b.alarmed)drift_b++;
            if(injected&&c.result.state==P3_ASSOCIATION&&bad)drift_c++;
            if(injected&&pa.results[0].state==P2_ASSOCIATION&&bad)drift_pa++;
            if(injected&&pb.results[0].state==P2_ASSOCIATION&&bad)drift_pb++;
            if(bad){if(threshold_streak<3u)++threshold_streak;}else threshold_streak=0u;
            if(threshold_streak>=3u)threshold_alarm=1u;
            if(injected&&threshold_alarm)drift_threshold++;
            (void)p3_adaptive_observe(&a,v,3u);(void)p3_sequential_observe(&b,v,3u);(void)p3_rare_observe(&c,v,3u);(void)p2_windowed_observe(&pb,v,3u);
            if(!first_a&&a.result.state!=P3_ASSOCIATION)first_a=i+1u;
            if(!first_b&&b.alarmed)first_b=i+1u;
            if(!first_pb&&pb.results[0].state!=P2_ASSOCIATION)first_pb=i+1u;
            if(!first_threshold&&threshold_alarm)first_threshold=i+1u;
        }
        double denom=(double)SEEDS*normal;
        delay[0]+=first_a;delay[1]+=first_b;delay[2]+=fault;delay[3]+=fault;delay[4]+=first_pb;delay[5]+=first_threshold;
        miss[0]+=fault_n?100.0*(1.0-(double)drift_a/fault_n):0.0;miss[1]+=fault_n?100.0*(1.0-(double)drift_b/fault_n):0.0;
        miss[2]+=fault_n?100.0*(1.0-(double)drift_c/fault_n):0.0;miss[3]+=fault_n?100.0*(1.0-(double)drift_pa/fault_n):0.0;miss[4]+=fault_n?100.0*(1.0-(double)drift_pb/fault_n):0.0;
        miss[5]+=fault_n?100.0*(1.0-(double)drift_threshold/fault_n):0.0;
        unk[0]+=100.0*aunknown/normal;unk[2]+=100.0*(c.result.state==P3_UNKNOWN);unk[4]+=100.0*(pb.results[0].state==P2_UNKNOWN);
        (void)denom;
    }
    /* False alarms are normal non-fault exceptions; report the explicit rate. */
    double denominator=(double)SEEDS*normal;
    for(unsigned i=0;i<6;i++)fa[i]=fa[i]*10000.0/denominator;
    for(unsigned i=0;i<6;i++){miss[i]/=SEEDS;delay[i]/=SEEDS;}
    print_result("stable_to_fault","A-decayed",fa[0],miss[0],delay[0],unk[0]/SEEDS,(uint32_t)sizeof(p3_adaptive));
    print_result("stable_to_fault","B-SPRT",fa[1],miss[1],delay[1],0.0,(uint32_t)sizeof(p3_sequential));
    print_result("stable_to_fault","C-exact-rare",fa[2],miss[2],delay[2],unk[2]/SEEDS,(uint32_t)sizeof(p3_rare));
    print_result("stable_to_fault","P2-A-frozen",fa[3],miss[3],delay[3],0.0,(uint32_t)sizeof(p2_evidence));
    print_result("stable_to_fault","P2-B-window",fa[4],miss[4],delay[4],unk[4]/SEEDS,(uint32_t)sizeof(p2_windowed));
    print_result("stable_to_fault","threshold-3-streak",fa[5],miss[5],delay[5],0.0,(uint32_t)sizeof(uint32_t));
    return 1;
}
static int adaptation_profile(void)
{
    uint64_t sums[7]={0};
    for(uint32_t seed=0;seed<SEEDS;seed++){
        rng r={UINT32_C(0x94d049bb)^(seed*UINT32_C(0x9e3779b9))};
        p3_adaptive_config cfg={100000u,990000u,30u,2048u};p3_adaptive m;
        if(!p3_adaptive_init(&m,&cfg))return 0;
        for(uint32_t i=0;i<6000u;i++)(void)p3_adaptive_observe(&m,frame(&r,20000u,0),3u);
        uint32_t unknown=0u,rejected=0u,recovered=0u;
        for(uint32_t i=0;i<5000u;i++){
            (void)p3_adaptive_observe(&m,frame(&r,250000u,0),3u);
            if(!unknown&&m.result.state==P3_UNKNOWN)unknown=i+1u;
            if(!rejected&&m.result.state==P3_NOT_ASSOCIATED)rejected=i+1u;
        }
        for(uint32_t i=0;i<5000u;i++){
            (void)p3_adaptive_observe(&m,frame(&r,20000u,0),3u);
            if(!recovered&&m.result.state==P3_ASSOCIATION)recovered=i+1u;
        }
        sums[0]+=unknown;sums[1]+=rejected;sums[2]+=recovered;
        if(!p3_adaptive_init(&m,&cfg))return 0;
        for(uint32_t i=0;i<6000u;i++)(void)p3_adaptive_observe(&m,frame(&r,20000u,0),3u);
        uint32_t grad_unknown=0u,grad_reject=0u;
        for(uint32_t i=0;i<5000u;i++){
            uint32_t p=20000u+(uint32_t)((uint64_t)i*230000u/4999u);
            (void)p3_adaptive_observe(&m,frame(&r,p,0),3u);
            if(!grad_unknown&&m.result.state==P3_UNKNOWN)grad_unknown=i+1u;
            if(!grad_reject&&m.result.state==P3_NOT_ASSOCIATED)grad_reject=i+1u;
        }
        sums[3]+=grad_unknown;sums[4]+=grad_reject;
        if(!p3_adaptive_init(&m,&cfg))return 0;
        for(uint32_t i=0;i<6000u;i++)(void)p3_adaptive_observe(&m,frame(&r,20000u,0),3u);
        uint32_t reversal=0u,relearn=0u;
        for(uint32_t i=0;i<5000u;i++){
            (void)p3_adaptive_observe(&m,frame(&r,980000u,0),3u);
            if(!reversal&&m.result.state==P3_NOT_ASSOCIATED)reversal=i+1u;
        }
        for(uint32_t i=0;i<5000u;i++){
            (void)p3_adaptive_observe(&m,frame(&r,20000u,0),3u);
            if(!relearn&&m.result.state==P3_ASSOCIATION)relearn=i+1u;
        }
        sums[5]+=reversal;sums[6]+=relearn;
    }
    printf("adaptive_drift sudden_to_unknown=%.1f sudden_to_not_associated=%.1f recover_to_association=%.1f gradual_to_unknown=%.1f gradual_to_not_associated=%.1f reversal_to_not_associated=%.1f relearn_association=%.1f seeds=10 window=2048\n",
        (double)sums[0]/SEEDS,(double)sums[1]/SEEDS,(double)sums[2]/SEEDS,(double)sums[3]/SEEDS,(double)sums[4]/SEEDS,(double)sums[5]/SEEDS,(double)sums[6]/SEEDS);
    return 1;
}
static int sequential_cost_sweep(void)
{
    const uint32_t alphas[]={10000u,6000u,4000u};
    for(unsigned a=0;a<3;a++){
        uint32_t false_episodes=0u,delay_sum=0u,missed_faults=0u,total_faults=0u;
        for(uint32_t seed=0;seed<SEEDS;seed++){
            p3_seq_config cfg={20000u,250000u,alphas[a],100000u,256u,2000u};p3_sequential m;
            rng nr={UINT32_C(0x31415926)^(seed*UINT32_C(0x9e3779b9))};
            if(!p3_sequential_init(&m,&cfg))return 0;
            for(uint32_t i=0;i<20000u;i++)(void)p3_sequential_observe(&m,frame(&nr,20000u,0),3u);
            false_episodes+=m.alarms;
            rng fr={UINT32_C(0x27182818)^(seed*UINT32_C(0x85ebca6b))};
            if(!p3_sequential_init(&m,&cfg))return 0;
            uint32_t first=0u;
            for(uint32_t i=0;i<5000u;i++){
                uint8_t inj=0u,v=fault_frame(&fr,&inj);total_faults+=inj;
                if(inj&&!m.alarmed)missed_faults++;
                (void)p3_sequential_observe(&m,v,3u);
                if(!first&&m.alarmed)first=i+1u;
            }
            delay_sum+=first?first:5001u;
        }
        printf("sequential_validation alpha_ppm=%u false_alarm_streams=%u_of_10 false_episodes_per_10000=%.3f fault_detection_delay_mean=%.1f missed_fault_pct=%.2f beta_ppm=100000 validation_seeds=10\n",
               alphas[a],false_episodes,10000.0*(double)false_episodes/(10.0*20000.0),(double)delay_sum/10.0,
               total_faults?100.0*(double)missed_faults/total_faults:0.0);
    }
    return 1;
}
static int rare_evidence(void)
{
    double discovered[4]={0},unknown[4]={0},precision[4]={0};
    const char*names[]={"C-exact-rare","P2-A-Hoeffding","P2-C-Beta","dense-frequency"};
    for(uint32_t seed=0;seed<SEEDS;seed++){
        rng r={UINT32_C(0x243f6a88)^(seed*UINT32_C(0x9e3779b9))};
        p3_rare c;p3_rare_config rc={100000u,10000u,30u,5000u};p2_config pc={8u,30u,100000u,10000u,P2_MAX_RULES,0u};p2_evidence a;p2_beta beta;
        if(!p3_rare_init(&c,&rc))return 0;
        p2_evidence_init(&a,&pc);p2_beta_init(&beta,&pc);
        uint32_t good=0,bad=0,ante=0;
        for(uint32_t i=0;i<100000u;i++){
            uint8_t v=frame(&r,10000u,1);if(v&1u){++ante;if(v&2u)++good;else ++bad;}
            (void)p3_rare_observe(&c,v,3u);(void)p2_evidence_observe(&a,v,3u);(void)p2_beta_observe(&beta,v,3u);
        }
        p2_evidence_classify(&a);
        /* Evaluate a separate held-out stream, not the training observations. */
        uint32_t hold_good=0,hold_bad=0;for(uint32_t i=0;i<20000u;i++){uint8_t v=frame(&r,10000u,1);if(v&1u){if(v&2u)++hold_good;else ++hold_bad;}}
        uint8_t truth=(uint8_t)(hold_good+hold_bad>=30u&&((uint64_t)hold_bad*Q<=(uint64_t)(hold_good+hold_bad)*100000u));
        uint8_t models[]={ (uint8_t)(c.result.state==P3_ASSOCIATION), (uint8_t)(a.results[0].state==P2_ASSOCIATION), (uint8_t)(beta.results[0].state==P2_ASSOCIATION), (uint8_t)(ante>=30u&&(uint64_t)bad*Q<=(uint64_t)(good+bad)*100000u) };
        for(unsigned j=0;j<4;j++){discovered[j]+=models[j];unknown[j]+=(j==0?c.result.state==P3_UNKNOWN:j==1?a.results[0].state==P2_UNKNOWN:j==2?beta.results[0].state==P2_UNKNOWN:0);precision[j]+=(double)(models[j]&&truth);}
        (void)good;(void)bad;(void)ante;
    }
    for(unsigned i=0;i<4;i++)printf("rare_result model=%s discovered_per_seed=%.2f precision=%.3f unknown_pct=%.2f state_bytes=%u seeds=10 independent_train_eval=1\n",names[i],discovered[i]/10.0,discovered[i]?precision[i]/discovered[i]:0.0,unknown[i]*10.0,i==0?(unsigned)sizeof(p3_rare):i==1?(unsigned)sizeof(p2_evidence):i==2?(unsigned)sizeof(p2_beta):8u);
    return 1;
}
int main(void)
{
    if(!stable_and_drift()||!adaptation_profile()||!sequential_cost_sweep()||!rare_evidence()||!discovery_campaign()||!performance_campaign())return 2;
    printf("candidate_state_bytes adaptive=%u sequential=%u rare=%u phase2_A=%u phase2_B=%u phase2_C=%u\n",(unsigned)sizeof(p3_adaptive),(unsigned)sizeof(p3_sequential),(unsigned)sizeof(p3_rare),(unsigned)sizeof(p2_evidence),(unsigned)sizeof(p2_windowed),(unsigned)sizeof(p2_beta));
    puts("phase3_campaign=PASS seeds=10 heldout_streams=independent candidates=A,B,C baselines=CE-006,P2-A,P2-B,P2-C,dense,sparse");
    return 0;
}
