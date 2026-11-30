#include "phase5.h"
#include <stdint.h>
#include <stdio.h>
#include <string.h>

enum { NORMAL, REPEATED, INTERMITTENT, PERMANENT, DRIFT, MISMATCH, ADVERSARIAL, NW };
typedef struct { uint64_t false_alarms, normal_obs, detected, missed, delay_sum, delay_n, alarms; } stats;
typedef struct { uint64_t x; } rng;
static uint32_t rand32(rng*r){uint64_t x=r->x;x^=x>>12;x^=x<<25;x^=x>>27;r->x=x;return(uint32_t)((x*UINT64_C(2685821657736338717))>>32);}
static int coin(rng*r,uint32_t ppm){return rand32(r)%1000000u<ppm;}
static uint32_t pbad(unsigned w,unsigned t)
{
    if(w==REPEATED&&((t>=30000u&&t<30500u)||(t>=60000u&&t<60500u)||(t>=90000u&&t<90500u)))return 300000u;
    if(w==INTERMITTENT&&(t%10000u)>=5000u&&(t%10000u)<5100u)return 500000u;
    if(w==PERMANENT&&t>=30000u)return 300000u;
    if(w==DRIFT&&t>=30000u){uint32_t d=t-30000u;return d>50000u?120000u:20000u+d*2u;}
    if(w==MISMATCH)return 80000u;
    if(w==ADVERSARIAL)return((t/128u)&1u)?350000u:20000u;
    return 20000u;
}
static int injected(unsigned w,unsigned t)
{
    if(w==REPEATED)return(t>=30000u&&t<30500u)||(t>=60000u&&t<60500u)||(t>=90000u&&t<90500u);
    if(w==INTERMITTENT)return(t%10000u)>=5000u&&(t%10000u)<5100u;
    return(w==PERMANENT&&t>=30000u);
}
static p5_config config(p5_kind k){p5_config c={512u,256u,32u,120000u,350000u,1500000u,2048u,40000u,140000u,k};return c;}
static void record(stats*s,unsigned t,int alarm,int fault)
{
    (void)t;
    if(!fault){s->normal_obs++;if(alarm)s->false_alarms++;}
    if(alarm)s->alarms++;
}
static void run_p5(stats*s,unsigned w,unsigned seed,p5_kind kind)
{
    rng tr={UINT64_C(0x91e10da5c79e7b1d)^((uint64_t)seed*17u)},ev={UINT64_C(0xd1b54a32d192ed03)^((uint64_t)seed*7919u)};
    p5_monitor m;p5_config c=config(kind);unsigned t;int prev_fault=0,episode_detected=0;unsigned episode_start=0;
    if(!p5_init(&m,&c)||p5_start(&m)!=P5_OK)return;
    for(t=0;t<c.training_observations;t++)(void)p5_observe(&m,(uint8_t)coin(&tr,20000u),1u);
    for(t=0;t<120000u;t++){
        int fault=injected(w,t),bad=coin(&ev,pbad(w,t));p5_state old=m.state;
        if(fault&&!prev_fault){episode_start=t;episode_detected=0;}
        if(w==ADVERSARIAL&&(t%256u)<64u)bad=1;
        (void)p5_observe(&m,(uint8_t)bad,1u);
        if(old!=P5_ALARM&&m.state==P5_ALARM){
            record(s,t,1,fault);
            if(fault&&!episode_detected){episode_detected=1;s->detected++;s->delay_sum+=(uint64_t)(t-episode_start);s->delay_n++;}
            (void)p5_acknowledge(&m);
        }else record(s,t,0,fault);
        if(prev_fault&&!fault&&!episode_detected)s->missed++;
        prev_fault=fault;
    }
    if(prev_fault&&!episode_detected)s->missed++;
}
static void baseline(stats*s,unsigned w,unsigned seed,unsigned type)
{
    rng r={UINT64_C(0xd1b54a32d192ed03)^((uint64_t)seed*7919u)};double llr=0.0,ew=20000.0;unsigned hits=0,recovery=0,t;int alarm=0,prev_fault=0,episode_detected=0;unsigned episode_start=0;
    for(t=0;t<120000u;t++){
        int fault=injected(w,t),bad=coin(&r,pbad(w,t)),trigger=0;
        if(fault&&!prev_fault){episode_start=t;episode_detected=0;}
        if(w==ADVERSARIAL&&(t%256u)<64u)bad=1;
        if(!alarm){
            if(type==0u||type==1u){llr+=bad?2.708050201:-0.356674944;if(type==0u&&llr<0)llr=0;if(type==1u&&llr<=-4.0)llr=0;trigger=llr>=(type==0u?12.0:12.0);if(trigger)llr=0;}
            else if(type==2u){ew+=(double)((bad?1000000:0)-ew)/32.0;trigger=ew>=180000.0;}
            else if(type==3u){hits=bad?hits+1u:0u;trigger=hits>=3u;if(trigger)hits=0;}
            else {if(t<2000u){hits=bad?hits+1u:0u;trigger=hits>=3u;if(trigger)hits=0;}}
            if(trigger){alarm=1;recovery=0;}
        }else{
            recovery=bad?0u:recovery+1u;
            if(recovery>=32u){alarm=0;recovery=0;}
        }
        record(s,t,trigger,fault);
        if(trigger&&fault&&!episode_detected){episode_detected=1;s->detected++;s->delay_sum+=(uint64_t)(t-episode_start);s->delay_n++;}
        if(prev_fault&&!fault&&!episode_detected)s->missed++;
        prev_fault=fault;
    }
    if(prev_fault&&!episode_detected)s->missed++;
}
int main(void)
{
    static const char*work[NW]={"normal","repeated","intermittent","permanent","normal_drift","model_mismatch","adversarial"};
    static const char*cn[]={"rearmed_cusum","adaptive_ewma","dual_timescale"};
    static const char*bn[]={"cusum","rearmed_sprt","ewma","three_hit","phase4_B"};
    stats cst[3][NW]={{{0}}},bst[5][NW]={{{0}}};unsigned w,s,k;
    for(w=0;w<NW;w++)for(s=0;s<20u;s++){
        for(k=0;k<3u;k++)run_p5(&cst[k][w],w,s,(p5_kind)k);
        for(k=0;k<5u;k++)baseline(&bst[k][w],w,s,k);
    }
    for(w=0;w<NW;w++){
        for(k=0;k<3u;k++){stats*q=&cst[k][w];uint64_t epi=(w==REPEATED?60u:w==INTERMITTENT?240u:w==PERMANENT?20u:0u);
            printf("PHASE5 workload=%s detector=%s seeds=20 injected_episodes=%llu detected=%llu missed=%llu false_alarms=%llu normal_obs=%llu FA_per_10k=%.5f mean_detection_index=%.2f state_bytes=%u\n",work[w],cn[k],(unsigned long long)epi,(unsigned long long)q->detected,(unsigned long long)q->missed,(unsigned long long)q->false_alarms,(unsigned long long)q->normal_obs,q->normal_obs?10000.0*(double)q->false_alarms/(double)q->normal_obs:0.0,q->delay_n?(double)q->delay_sum/(double)q->delay_n:0.0,(unsigned)sizeof(p5_monitor));}
        for(k=0;k<5u;k++){stats*q=&bst[k][w];uint64_t epi=(w==REPEATED?60u:w==INTERMITTENT?240u:w==PERMANENT?20u:0u);
            printf("PHASE5 workload=%s detector=%s seeds=20 injected_episodes=%llu detected=%llu missed=%llu false_alarms=%llu normal_obs=%llu FA_per_10k=%.5f mean_detection_index=%.2f state_bytes=not-measured\n",work[w],bn[k],(unsigned long long)epi,(unsigned long long)q->detected,(unsigned long long)q->missed,(unsigned long long)q->false_alarms,(unsigned long long)q->normal_obs,q->normal_obs?10000.0*(double)q->false_alarms/(double)q->normal_obs:0.0,q->delay_n?(double)q->delay_sum/(double)q->delay_n:0.0);}
    }
    return 0;
}
