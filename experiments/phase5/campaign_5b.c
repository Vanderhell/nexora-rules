#include "phase5.h"
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

/* Phase 5B preregistered calibration: thresholds are selected only on the
   validation stream, then frozen for all held-out workloads. */
enum { SEEDS=20, VAL_N=200000u, TEST_N=120000u, DETECTORS=6, BUDGETS=3 };
enum { ADAPTIVE, REARMED, DUAL, CUSUM, FIXED_EWMA, SPRT };
enum { STABLE, DRIFT, SHIFT, SUSTAINED, REPEATED, INTERMITTENT, RARE, NOISY,
       MISSING, CONTAMINATION, MISMATCH, ADVERSARIAL, WORKLOADS };
static const double budgets[BUDGETS]={0.01,0.1,1.0};
static const char*dn[DETECTORS]={"adaptive_ewma","rearmed_cusum","dual_timescale","fixed_cusum","fixed_ewma","rearmed_sprt"};
static const char*wn[WORKLOADS]={"stable","normal_drift","normal_shift","sustained_fault","repeated_faults","short_intermittent","rare_antecedent","noisy","missing","learning_contamination","model_mismatch","adversarial_transition"};
static const uint32_t grid[DETECTORS][8]={
 {20000,40000,80000,120000,180000,260000,360000,480000},
 {1500000,3000000,6000000,12000000,24000000,48000000,96000000,192000000},
 {1500000,3000000,6000000,12000000,24000000,48000000,96000000,192000000},
 {4,6,8,10,12,16,24,32},
 {20000,40000,80000,120000,180000,260000,360000,480000},
 {4,6,8,10,12,16,24,32}};
typedef struct {uint64_t x;} rng;
typedef struct {uint64_t fa,active_normal,episodes,detected,missed,unknown,inactive,delay_sum,delay_n,recovery_sum,recovery_n,model_updates,initial_model,final_model;uint32_t delays[256];} stats;
typedef struct {uint64_t fa,active;} calibration;
typedef struct {double score,ewma,delta_bad,delta_good;unsigned recovery;uint8_t alarm;} base_state;
static uint32_t rnd(rng*r){uint64_t x=r->x;x^=x>>12;x^=x<<25;x^=x>>27;r->x=x;return(uint32_t)((x*UINT64_C(2685821657736338717))>>32);}
static int bern(rng*r,uint32_t p){return rnd(r)%1000000u<p;}
static uint32_t p0_at(unsigned w,unsigned t)
{
 if(w==DRIFT&&t>20000u)return 20000u+(uint32_t)(((uint64_t)(t-20000u)*60000u)/100000u);
 if(w==SHIFT&&t>=40000u)return 80000u;
 if(w==MISMATCH)return 80000u;
 if(w==ADVERSARIAL&&((t/512u)&1u))return 90000u;
 return 20000u;
}
static uint32_t p1_at(unsigned w,unsigned t)
{
 if(w==SUSTAINED&&t>=30000u&&t<90000u)return 300000u;
 if(w==REPEATED&&((t>=20000u&&t<23000u)||(t>=45000u&&t<48000u)||(t>=70000u&&t<73000u)))return 300000u;
 if(w==INTERMITTENT&&(t%10000u)<100u)return 500000u;
 if(w==RARE)return 250000u;
 if(w==NOISY)return(t>=30000u&&t<90000u)?300000u:20000u;
 if(w==CONTAMINATION)return(t>=30000u&&t<90000u)?300000u:20000u;
 if(w==ADVERSARIAL&&((t/512u)&1u))return 350000u;
 return p0_at(w,t);
}
static int fault_at(unsigned w,unsigned t)
{
 if(w==SUSTAINED||w==NOISY||w==CONTAMINATION)return t>=30000u&&t<90000u;
 if(w==REPEATED)return(t>=20000u&&t<23000u)||(t>=45000u&&t<48000u)||(t>=70000u&&t<73000u);
 if(w==INTERMITTENT)return(t%10000u)<100u;
 if(w==RARE)return(t>=30000u&&t<90000u);
 return 0;
}
static uint32_t observed_p(unsigned w,unsigned t,int fault)
{
 uint32_t p=fault?p1_at(w,t):p0_at(w,t);
 if(w==NOISY){uint64_t flip=(uint64_t)(1000000u-p)*30000u+(uint64_t)p*30000u;return(uint32_t)(((uint64_t)p*940000u+flip)/1000000u);}
 return p;
}
static void fit_training(unsigned w,unsigned seed,double*p0,double*p1)
{
 rng a={UINT64_C(0x747261696e303030)^((uint64_t)seed*UINT64_C(0x9e3779b97f4a7c15))^w};
 rng b={UINT64_C(0x747261696e313131)^((uint64_t)seed*UINT64_C(0xd1342543de82ef95))^w};
 uint64_t n0=0,n1=0,k0=0,k1=0;
 for(unsigned i=0;i<10000u;i++){
  uint32_t pn=(w==CONTAMINATION&&i<2000u)?80000u:20000u;
  k0+=(uint64_t)bern(&a,pn);k1+=(uint64_t)bern(&b,250000u);n0++;n1++;
 }
 *p0=(double)k0/(double)n0;*p1=(double)k1/(double)n1;
}
static int active_sample(rng*r,unsigned w,unsigned t)
{if(w==RARE)return bern(r,5000u);if(w==MISSING)return !((t%10000u)<2000u);return 1;}
static void train_p5(p5_monitor*m,unsigned detector,unsigned seed,unsigned workload)
{
 p5_config c={512u,256u,32u,120000u,350000u,1500000u,2048u,40000u,140000u,(p5_kind)(detector==ADAPTIVE?P5_ADAPTIVE_EWMA:detector==REARMED?P5_REARMED_CUSUM:P5_DUAL_TIMESCALE)};
 c.kind=(p5_kind)(detector==ADAPTIVE?P5_ADAPTIVE_EWMA:detector==DUAL?P5_DUAL_TIMESCALE:P5_REARMED_CUSUM);
 (void)p5_init(m,&c);(void)p5_start(m);
 rng tr={UINT64_C(0x747261696e000001)^((uint64_t)seed<<32)^workload};
 for(unsigned i=0;i<c.training_observations;i++){
  uint32_t p=(workload==CONTAMINATION&&i<128u)?80000u:20000u;
  (void)p5_observe(m,(uint8_t)bern(&tr,p),1u);
 }
}
static int p5_step(p5_monitor*m,unsigned det,uint32_t h,int bad,int known,int acknowledge)
{
 p5_state old=m->state;
 if(det==ADAPTIVE){m->cfg.adaptive_alarm_margin_ppm=h;m->cfg.adaptive_suspect_margin_ppm=h/2u;}
 else {m->cfg.alarm_q=h;m->cfg.suspect_q=(h*2u)/3u;m->cfg.suspect_clear_q=h/3u;}
 (void)p5_observe(m,(uint8_t)bad,(uint8_t)known);
 int alarm=old!=P5_ALARM&&m->state==P5_ALARM;
 if(alarm&&acknowledge)(void)p5_acknowledge(m);
 return alarm;
}
static int base_step(base_state*s,unsigned det,uint32_t h,int bad,int known,double p0)
{
 if(!known)return 0;
 if(s->alarm){s->recovery=bad?0u:s->recovery+1u;if(s->recovery>=32u){s->alarm=0;s->recovery=0;}return 0;}
 int trigger=0;
 if(det==CUSUM||det==SPRT){double x=bad?s->delta_bad:s->delta_good;s->score+=x;if(det==CUSUM&&s->score<0)s->score=0;if(det==SPRT&&s->score<=-4.0)s->score=0;trigger=s->score>=(double)h;if(trigger)s->score=0;}
 else {s->ewma+=((bad?1.0:0.0)-s->ewma)/32.0;trigger=s->ewma>=p0+(double)h/1000000.0;}
 if(trigger){s->alarm=1;s->recovery=0;}return trigger;
}
static void base_init(base_state*s,double p0,double p1)
{memset(s,0,sizeof(*s));s->ewma=p0;s->delta_bad=log(p1/p0);s->delta_good=log((1.0-p1)/(1.0-p0));}
static calibration validation_fa(unsigned det,uint32_t h)
{
 uint64_t false_alarms=0,active_normal=0;
 for(unsigned s=0;s<SEEDS;s++){
  rng r={UINT64_C(0x76616c6964617465)^((uint64_t)s*UINT64_C(0x9e3779b97f4a7c15))};
  p5_monitor pm={0};train_p5(&pm,det,s,STABLE);base_state bs;double p0,p1;fit_training(STABLE,s,&p0,&p1);base_init(&bs,p0,p1);
  for(unsigned t=0;t<VAL_N;t++){
   int known=active_sample(&r,MISSING,t);int bad=bern(&r,20000u);int a;
   int was_active=known&&(det>=3?!bs.alarm:(pm.state==P5_MONITORING||pm.state==P5_SUSPECT));
   if(det<3)a=p5_step(&pm,det,h,bad,known,1);else a=base_step(&bs,det,h,bad,known,p0);
   if(was_active)active_normal++;
   if(was_active&&a)false_alarms++;
  }
 }
 calibration c={false_alarms,active_normal};return c;
}
static double fa_upper95(uint64_t fa,uint64_t n)
{if(!n)return 1e99;if(!fa)return 30000.0/(double)n;double k=(double)fa;return 10000.0*(k+1.96*sqrt(k)+1.92)/(double)n;}
static void record(stats*s,int fault,int alarm,int active)
{if(active&&!fault){s->active_normal++;if(alarm)s->fa++;}}
static uint32_t ewma_reference_step(uint32_t old,uint32_t sample,uint32_t window)
{int64_t d=(int64_t)sample-(int64_t)old;int64_t q=d/(int64_t)window;if(d&&q==0)q=d>0?1:-1;return(uint32_t)((int64_t)old+q);}
static void heldout(stats*out,unsigned det,uint32_t h,unsigned w,unsigned seed,unsigned ablation)
{
 rng r={UINT64_C(0x686f6c646f757400)^((uint64_t)seed*UINT64_C(0xd1342543de82ef95))^((uint64_t)w<<48)};
 p5_monitor pm={0};base_state bs;if(det<3)train_p5(&pm,det,seed+1000u,w);
 int prev=0,episode_detected=0,recovering=0;unsigned start=0,recovery_start=0;double p0,p1;fit_training(w,seed,&p0,&p1);base_init(&bs,p0,p1);
 if(det<3)out->initial_model+=pm.normal_ppm;
 if(det==DUAL&&ablation==3u)pm.cfg.long_window=1000000u;
 for(unsigned t=0;t<TEST_N;t++){
  int fault=fault_at(w,t),known=active_sample(&r,w,t);uint32_t p=observed_p(w,t,fault);int bad=bern(&r,p);int a=0;
  p5_state oldstate=det<3?pm.state:P5_MONITORING;uint32_t oldmodel=det<3?pm.normal_ppm:0u;
  if(fault&&!prev){out->episodes++;episode_detected=0;start=t;}
  int was_active=known&&(det>=3?!bs.alarm:(pm.state==P5_MONITORING||pm.state==P5_SUSPECT));
  if(det<3){uint64_t updates_before=pm.model_updates;a=p5_step(&pm,det,h,bad,known,ablation!=4u);
   if(known&&ablation==1u){pm.normal_ppm=oldmodel;pm.model_updates=updates_before;}
   if(known&&ablation==2u&&oldstate==P5_SUSPECT&&pm.state!=P5_ALARM){uint32_t before=pm.normal_ppm;pm.normal_ppm=ewma_reference_step(pm.normal_ppm,bad?1000000u:0u,pm.cfg.adaptation_window*16u);if(before!=pm.normal_ppm&&pm.model_updates<UINT64_MAX)pm.model_updates++;}
  }else a=base_step(&bs,det,h,bad,known,p0);
  record(out,fault,a,was_active);
  if(!known)out->unknown++;
  if(!was_active)out->inactive++;
  if(a&&!recovering){recovering=1;recovery_start=t;}
  if(recovering&&det<3&&oldstate==P5_RECOVERY&&pm.state==P5_MONITORING){out->recovery_sum+=t-recovery_start+1u;out->recovery_n++;recovering=0;}
  if(recovering&&det>=3&&!bs.alarm&&t>recovery_start){out->recovery_sum+=t-recovery_start+1u;out->recovery_n++;recovering=0;}
  if(a&&fault&&!episode_detected){episode_detected=1;out->detected++;uint32_t delay=t-start+1u;if(out->delay_n<256u)out->delays[out->delay_n++]=delay;out->delay_sum+=delay;}
  if(prev&&!fault&&!episode_detected)out->missed++;
  prev=fault;
 }
 if(prev&&!episode_detected)out->missed++;
 if(det<3){out->final_model+=pm.normal_ppm;out->model_updates+=pm.model_updates;}
}
static void sort(uint32_t*a,unsigned n){for(unsigned i=1;i<n;i++){uint32_t v=a[i];unsigned j=i;while(j&&a[j-1]>v){a[j]=a[j-1];--j;}a[j]=v;}}
static void host_cost(void)
{
 const unsigned n=50000000u;p5_monitor m;p5_config c={512u,256u,32u,120000u,350000u,1500000u,2048u,20000u,40000u,P5_ADAPTIVE_EWMA};
 (void)p5_init(&m,&c);(void)p5_start(&m);for(unsigned i=0;i<512u;i++)(void)p5_observe(&m,(uint8_t)(i%50u==0u),1u);
 m.cfg.adaptive_alarm_margin_ppm=40000u;m.cfg.adaptive_suspect_margin_ppm=20000u;
 clock_t a=clock();for(unsigned i=0;i<n;i++){p5_state old=m.state;(void)p5_observe(&m,(uint8_t)(i%50u==0u),1u);if(old!=P5_ALARM&&m.state==P5_ALARM)(void)p5_acknowledge(&m);}clock_t b=clock();
 base_state s;double p0=.02,p1=.25;base_init(&s,p0,p1);clock_t c0=clock();for(unsigned i=0;i<n;i++)(void)base_step(&s,CUSUM,12u,(int)(i%50u==0u),1,p0);clock_t d0=clock();
 printf("HOST_COST updates=%u adaptive_EWMA_us_per_observation=%.6f fixed_CUSUM_us_per_observation=%.6f state_bytes=%u/%u checksums=%llu/%.3f clock_ticks_per_sec=%ld\n",n,1e6*(double)(b-a)/((double)CLOCKS_PER_SEC*n),1e6*(double)(d0-c0)/((double)CLOCKS_PER_SEC*n),(unsigned)sizeof(p5_monitor),(unsigned)sizeof(base_state),(unsigned long long)m.observations,s.score+s.ewma+(double)s.alarm,(long)CLOCKS_PER_SEC);
}
int main(void)
{
 for(unsigned d=0;d<DETECTORS;d++){
  calibration rates[8];for(unsigned g=0;g<8u;g++)rates[g]=validation_fa(d,grid[d][g]);
  for(unsigned b=0;b<BUDGETS;b++){
  uint64_t valfa=UINT64_MAX;uint32_t h=0u;
  for(unsigned g=0;g<8u;g++)if(fa_upper95(rates[g].fa,rates[g].active)<=budgets[b]){h=grid[d][g];valfa=rates[g].fa;break;}
  if(!h){printf("CALIBRATION detector=%s budget=%.2f/10000 infeasible\n",dn[d],budgets[b]);continue;}
  unsigned selected=0;while(selected<8u&&grid[d][selected]!=h)selected++;
  printf("CALIBRATION detector=%s budget=%.2f/10000 threshold=%u validation_FA_per_10k=%.6f upper95_per_10k=%.6f active=%llu seeds=%u\n",dn[d],budgets[b],h,(double)valfa*10000.0/(double)rates[selected].active,fa_upper95(valfa,rates[selected].active),(unsigned long long)rates[selected].active,SEEDS);
  for(unsigned w=0;w<WORKLOADS;w++){
   stats total={0};for(unsigned s=0;s<SEEDS;s++)heldout(&total,d,h,w,s,0u);
   sort(total.delays,(unsigned)total.delay_n);uint32_t p50=total.delay_n?total.delays[(total.delay_n-1u)*50u/100u]:0,p95=total.delay_n?total.delays[(total.delay_n-1u)*95u/100u]:0,p99=total.delay_n?total.delays[(total.delay_n-1u)*99u/100u]:0;
   printf("HELDOUT detector=%s budget=%.2f workload=%s seeds=20 episodes=%llu detected=%llu missed=%llu false_alarms=%llu active_normal=%llu FA_per_10k=%.5f FA_upper95=%.5f delay_p50/p95/p99=%u/%u/%u recovery_mean=%.2f unknown=%llu inactive=%llu model_updates=%llu model_start/end_ppm=%llu/%llu state_bytes=%u\n",dn[d],budgets[b],wn[w],(unsigned long long)total.episodes,(unsigned long long)total.detected,(unsigned long long)total.missed,(unsigned long long)total.fa,(unsigned long long)total.active_normal,total.active_normal?10000.0*(double)total.fa/(double)total.active_normal:0.0,fa_upper95(total.fa,total.active_normal),p50,p95,p99,total.recovery_n?(double)total.recovery_sum/(double)total.recovery_n:0.0,(unsigned long long)total.unknown,(unsigned long long)total.inactive,(unsigned long long)total.model_updates,(unsigned long long)(total.initial_model/SEEDS),(unsigned long long)(total.final_model/SEEDS),(unsigned)(d<3?sizeof(p5_monitor):sizeof(base_state)));
   if((d==ADAPTIVE&&b==1u&&(w==DRIFT||w==REPEATED||w==INTERMITTENT))||(d==DUAL&&b==2u&&(w==DRIFT||w==REPEATED||w==INTERMITTENT))){
    unsigned first=d==ADAPTIVE?1u:3u,last=d==ADAPTIVE?2u:3u;
    for(unsigned ab=first;ab<=last;ab++){stats v={0};for(unsigned s=0;s<SEEDS;s++)heldout(&v,d,h,w,s,ab);
     printf("ABLATION detector=%s mode=%s workload=%s detected=%llu missed=%llu false_alarms=%llu active_normal=%llu inactive=%llu recovery_mean=%.2f model_updates=%llu model_end_ppm=%llu\n",dn[d],ab==1u?"adaptation_off":ab==2u?"unguarded_updates":"long_timescale_disabled",wn[w],(unsigned long long)v.detected,(unsigned long long)v.missed,(unsigned long long)v.fa,(unsigned long long)v.active_normal,(unsigned long long)v.inactive,v.recovery_n?(double)v.recovery_sum/(double)v.recovery_n:0.0,(unsigned long long)v.model_updates,(unsigned long long)(v.final_model/SEEDS));
    }
    if(d==ADAPTIVE&&b==1u){stats v={0};for(unsigned s=0;s<SEEDS;s++)heldout(&v,d,h,w,s,4u);printf("ABLATION detector=%s mode=ack_recovery_off workload=%s detected=%llu missed=%llu false_alarms=%llu active_normal=%llu inactive=%llu\n",dn[d],wn[w],(unsigned long long)v.detected,(unsigned long long)v.missed,(unsigned long long)v.fa,(unsigned long long)v.active_normal,(unsigned long long)v.inactive);}
   }
  }
  }
 }
 host_cost();return 0;
}
