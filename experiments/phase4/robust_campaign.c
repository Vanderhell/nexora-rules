#include "phase3.h"
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { N=1000000, SEEDS=20, WORKLOADS=11, ND=5 };
enum { B=0, THREE=1, WINDOW=2, CUSUM=3, SPRT=4 };
static const char *names[ND]={"CandidateB","three-hit","5-of-8","CUSUM","exact-SPRT"};
static uint32_t rng;
static uint32_t trained_p0=20000u,trained_p1=250000u;
static double calibrated_cusum_h=12.3;
static uint32_t rnd(void){rng^=rng<<13;rng^=rng>>17;rng^=rng<<5;return rng;}
static int bern(uint32_t p){return rnd()%1000000u<p;}
static uint32_t delay_samples[ND][WORKLOADS][SEEDS*1000];
static int cmp_u32(const void*a,const void*b){uint32_t x=*(const uint32_t*)a,y=*(const uint32_t*)b;return(x>y)-(x<y);}
typedef struct {p3_sequential b;double llr,cusum,delta_bad,delta_good,upper,lower,k;unsigned streak,alarms,exhausted,episode_n,episodes;uint8_t ring[8],rp,rc;int latched;} D;
typedef struct {uint32_t streak;uint8_t alarmed;} three_state;
typedef struct {uint8_t bits[8],position,count,alarmed;} window_state;
typedef struct {double score;uint8_t alarmed;} cusum_state;
typedef struct {double score;uint16_t event_n,episodes;uint8_t alarmed,exhausted;} exact_sprt_state;
static void fit_training_hypotheses(void){uint64_t n0=0,b0=0,n1=0,b1=0;for(unsigned s=0;s<SEEDS;s++){rng=UINT32_C(0x31415927)^(s*UINT32_C(0x9e3779b9));if(!rng)rng=1;for(unsigned i=0;i<10000u;i++){b0+=(uint64_t)bern(20000u);++n0;b1+=(uint64_t)bern(250000u);++n1;}}trained_p0=(uint32_t)((b0*1000000u+n0/2u)/n0);trained_p1=(uint32_t)((b1*1000000u+n1/2u)/n1);}
static double validation_fa_rate(double h){uint64_t alarms=0;for(unsigned s=0;s<SEEDS;s++){rng=UINT32_C(0x27182819)^(s*UINT32_C(0x85ebca6b));if(!rng)rng=1;double score=0;for(unsigned t=0;t<100000u;t++){if(bern(200000u)){double x=bern(trained_p0)?log((double)trained_p1/trained_p0):log((double)(1000000u-trained_p1)/(1000000u-trained_p0));score=fmax(0.0,score+x-log(1.5));if(score>=h){++alarms;score=0;}}}}return(double)alarms*10000.0/(double)(SEEDS*100000u);}
static void calibrate_cusum(void){static const double grid[]={3.0,4.0,5.0,6.0,7.0,8.0,9.0,10.0,11.0,12.0,13.0,14.0};calibrated_cusum_h=grid[sizeof(grid)/sizeof(grid[0])-1u];for(size_t i=0;i<sizeof(grid)/sizeof(grid[0]);i++){if(validation_fa_rate(grid[i])<=0.1){calibrated_cusum_h=grid[i];break;}}}
static void init(D*d){memset(d,0,sizeof(*d));p3_seq_config c={trained_p0,trained_p1,10000u,100000u,256u,2000u};p3_sequential_init(&d->b,&c);d->delta_bad=log((double)trained_p1/trained_p0);d->delta_good=log((double)(1000000u-trained_p1)/(1000000u-trained_p0));uint32_t local=(uint32_t)(((uint64_t)c.alpha_ppm*(1000000u-c.beta_ppm)/1000000u)/c.max_episodes);d->upper=log((double)(1000000u-c.beta_ppm)/local);d->lower=log((double)c.beta_ppm/(1000000u-local));d->k=log(1.5);}
static int update(D*d,int bad,int valid,int mode){
 int alarm=0;
 if(mode==B){if(!d->b.exhausted){p3_sequential_observe(&d->b,bad?1u:3u,valid?3u:0u);alarm=d->b.last_decision==P3_SEQ_ALARM;if(d->b.exhausted)d->exhausted=1;}}
 else if(valid){if(mode==THREE){d->streak=bad?d->streak+1:0;alarm=d->streak>=3;}
 else if(mode==WINDOW){uint8_t old=d->ring[d->rp];d->rc=(uint8_t)(d->rc-old);d->ring[d->rp]=(uint8_t)bad;d->rc=(uint8_t)(d->rc+(uint8_t)bad);d->rp=(uint8_t)((d->rp+1u)&7u);alarm=d->rc>=5;}
 else {double x=bad?d->delta_bad:d->delta_good;if(mode==CUSUM){d->cusum=fmax(0.0,d->cusum+x-d->k);alarm=d->cusum>=calibrated_cusum_h;if(alarm)d->cusum=0;}else if(!d->exhausted){d->llr+=x;++d->episode_n;int terminal=0;alarm=d->llr>=d->upper;if(alarm||d->llr<=d->lower||d->episode_n>=256u)terminal=1;if(terminal){d->llr=0;d->episode_n=0;++d->episodes;if(d->episodes>=2000u)d->exhausted=1;}}}
 }
 if(alarm&&!d->latched){++d->alarms;d->latched=1;}
 if(!alarm&&mode!=B&&d->latched){if(mode==THREE&&d->streak==0)d->latched=0;else if(mode==WINDOW&&d->rc<5)d->latched=0;else if(mode>=CUSUM&&d->llr==0&&d->cusum==0)d->latched=0;}
 return alarm;
}
/* stable, sudden, intermittent, normal drift, p0 mismatch, weak fault, dropout, reversed, short, rare A, gradual fault */
static void probabilities(int w,unsigned t,uint32_t *pn,uint32_t *pf,int *fault){
 *pn=20000u;*pf=250000u;*fault=0;
 switch(w){case 0:break;case 1:*fault=t>=30000&&t<70000;break;case 2:*fault=(t%20000u)>=5000u&&(t%20000u)<5500u;break;
 case 3:*fault=0;*pn=20000u+(t*30000u)/N;break;case 4:*pn=70000u;break;case 5:*fault=t>=30000&&t<70000;*pf=120000u;break;
 case 6:*fault=t>=30000&&t<70000;break;case 7:*fault=t>=30000&&t<70000;*pn=*fault?300000u:20000u;*pf=5000u;break;
 case 8:*fault=(t%20000u)<100u;break;case 9:*fault=t>=30000&&t<70000;break;
 case 10:*fault=t>=30000&&t<70000;*pf=t<30000u?20000u:(t>=70000u?20000u:20000u+((t-30000u)*230000u)/40000u);break;}
}
int main(void){
 const char *wn[WORKLOADS]={"normal","sudden","intermittent","normal-drift","normal-mismatch","weak-fault","dropout","adversarial","short-intermittent","rare-antecedent","gradual-fault"};
 fit_training_hypotheses();calibrate_cusum();
 printf("TRAINING seeds=%u samples_per_hypothesis_per_seed=10000 p0_ppm=%u p1_ppm=%u\n",SEEDS,trained_p0,trained_p1);
 printf("VALIDATION seeds=%u observations_per_seed=100000 cusum_h=%.2f target_false_alarms_per_10000=0.100 observed=%.4f\n",SEEDS,calibrated_cusum_h,validation_fa_rate(calibrated_cusum_h));
 printf("STATE_BYTES CandidateB_total=%u three_hit=%zu fixed_window=%zu CUSUM=%zu exact_SPRT=%zu comparator_config_and_diagnostics=compile_time_or_excluded\n",(unsigned)sizeof(p3_sequential),sizeof(three_state),sizeof(window_state),sizeof(cusum_state),sizeof(exact_sprt_state));
 uint64_t obs[ND][WORKLOADS]={0},fa[ND][WORKLOADS]={0},episodes[ND][WORKLOADS]={0},missed[ND][WORKLOADS]={0},faultobs[ND][WORKLOADS]={0},unknown[WORKLOADS]={0},exhaust[ND][WORKLOADS]={0};
 uint64_t delays[ND][WORKLOADS]={0},dnum[ND][WORKLOADS]={0};
 for(unsigned w=0;w<WORKLOADS;w++)for(unsigned s=0;s<SEEDS;s++){
  rng=UINT32_C(0x6d2b79f5)^(s*UINT32_C(0x9e3779b9))^(w*UINT32_C(0x85ebca6b));if(!rng)rng=1;
  D d[ND];for(int j=0;j<ND;j++)init(&d[j]);unsigned prevfault=0,episode_start=0,detected[ND]={0};int prior_alarm[ND]={0};
  for(unsigned t=0;t<N;t++){
   uint32_t pn,pf;int fault;probabilities(w,t,&pn,&pf,&fault);
   int valid=(w!=6)||((rnd()%100u)>=((t%10000u)<1000u?45u:5u));
   int antecedent=bern(w==9u?10000u:200000u);int known=valid&&antecedent;int bad=known&&bern(fault?pf:pn);
   if(fault&&!prevfault){episode_start=t;for(int j=0;j<ND;j++){++episodes[j][w];detected[j]=0;}}
   if(fault&&known){for(int j=0;j<ND;j++)++faultobs[j][w];}
   for(int j=0;j<ND;j++){
    int was_active=(j==B)?!d[j].b.exhausted:(j==SPRT?!d[j].exhausted:1);
    uint32_t before_unknown=d[j].b.unknown_decisions;
    int a=update(&d[j],bad,known,j);if(was_active)++obs[j][w];
    if(!fault&&a&&!prior_alarm[j])++fa[j][w];
    if(fault&&known&&!detected[j]&&a){detected[j]=1;delays[j][w]+=t-episode_start+1;delay_samples[j][w][dnum[j][w]++]=t-episode_start+1;}
    if(fault&&known&&!detected[j]&&!a)++missed[j][w];
    prior_alarm[j]=a;
    if(j==B&&d[j].b.unknown_decisions!=before_unknown)++unknown[w];
   }
   if(!fault&&prevfault){for(int j=0;j<ND;j++){d[j].latched=0;}}
   prevfault=(unsigned)fault;
  }
  for(int j=0;j<ND;j++)exhaust[j][w]+=(j==B)?d[j].b.exhausted:d[j].exhausted;
 }
 printf("PHASE4 campaign seeds=%u obs_per_seed=%u\n",SEEDS,N);
 for(unsigned w=0;w<WORKLOADS;w++){
  printf("WORKLOAD %s unknown_decisions=%llu B_exposure=%llu B_exhausted_runs=%llu\n",wn[w],(unsigned long long)unknown[w],(unsigned long long)obs[B][w],(unsigned long long)exhaust[B][w]);
  for(int j=0;j<ND;j++){
   double miss=faultobs[j][w]?(double)missed[j][w]/(double)faultobs[j][w]:0.0;
   double faper=(double)fa[j][w]*10000.0/(double)obs[j][w];
   double delay=dnum[j][w]?(double)delays[j][w]/(double)dnum[j][w]:-1.0;
   uint32_t *ds=delay_samples[j][w];uint64_t dn=dnum[j][w];
   if(dn)qsort(ds,(size_t)dn,sizeof(*ds),cmp_u32);
   uint32_t p50=dn?ds[(dn-1u)*50u/100u]:0u,p95=dn?ds[(dn-1u)*95u/100u]:0u,p99=dn?ds[(dn-1u)*99u/100u]:0u,dmax=dn?ds[dn-1u]:0u;
   printf("  %-12s FA_per_10k=%.4f prealarm_event_miss=%.5f missed_episodes=%llu/%llu delay_mean/p50/p95/p99/max=%0.2f/%u/%u/%u/%u obs\n",names[j],faper,miss,(unsigned long long)(episodes[j][w]-dnum[j][w]),(unsigned long long)episodes[j][w],delay,p50,p95,p99,dmax);
  }
 }
 printf("STATE candidateB=%u bytes\n",(unsigned)sizeof(p3_sequential));
 return 0;
}
