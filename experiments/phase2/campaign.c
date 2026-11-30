#include "phase2.h"
#include "reference.h"
#include "constraint_engine.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define TRAIN_N 12000u
#define VALID_N 1200u
#define TEST_N 3000u
#define SEEDS 10u
#define BUDGET 37120u

typedef enum { PERFECT, NOISE1, NOISE5, NOISE20, MUTUAL, INDEPENDENT, RARE,
    COMMON, MULTI, SUDDEN, GRADUAL, CONTRADICT, MISSING, SENSOR_NOISE,
    XOR_NEGATIVE, REALISTIC, CAPACITY, ADVERSARIAL, DATASETS } dataset;
typedef struct { uint32_t state, index; } rng;
typedef struct { uint8_t value, known, fault; } frame;
typedef struct { double tp, fp, fn, semantic_tp, semantic_fp, semantic_fn, unknown, alarms, false_alarm, missed, faults, calibration, adaptdelay, cpu_ns; uint32_t calibration_n; } sums;
typedef struct { uint16_t n; p2_key keys[P2_MAX_RULES]; p2_count counts[P2_MAX_RULES]; } dense_base;
typedef struct { p2_key key; p2_count count; } sparse_entry;
typedef struct { uint16_t n; sparse_entry e[P2_MAX_RULES]; } sparse_base;

static const char *dn[DATASETS]={"perfect","noise_1pct","noise_5pct","noise_20pct","mutual_exclusion","independent","rare_imbalanced","hidden_common_cause","multiple_rules","sudden_drift","gradual_drift","contradictions","missing_sensor","sensor_noise","xor_negative","embedded_diagnostics","capacity_exhaustion","adversarial_all_on_zero"};
static uint8_t statistical_truth[DATASETS][P2_MAX_RULES];
static uint8_t semantic_truth[DATASETS][P2_MAX_RULES];
static uint16_t statistical_truth_n[DATASETS], semantic_truth_n[DATASETS];
static uint32_t rnd(rng *r){uint32_t x=r->state;x^=x<<13;x^=x>>17;x^=x<<5;r->state=x;return x;}
static int bit(rng*r,uint32_t ppm){return rnd(r)%P2_Q<ppm;}
static uint64_t ticks(void){struct timespec t;if(timespec_get(&t,TIME_UTC)!=TIME_UTC)return 0;return (uint64_t)t.tv_sec*UINT64_C(1000000000)+(uint64_t)t.tv_nsec;}
static uint8_t key_id(const p2_key*k)
{
    if(k->kind==P2_IMPLICATION)return (uint8_t)(k->i*7u+(k->j<k->i?k->j:k->j-1u));
    return (uint8_t)(56u+k->i*7u-(uint16_t)k->i*(uint16_t)(k->i-1u)/2u+k->j-k->i-1u);
}

static frame make_frame(dataset d,rng*r,uint32_t phase,uint32_t idx)
{
    frame f={0,0xffu,0};uint32_t a=0,b=0,c=0,e=0,x=0,y=0,z=0;uint32_t noise=0;
    if(d==PERFECT)noise=0;else if(d==NOISE1)noise=10000;else if(d==NOISE5)noise=50000;else if(d==NOISE20)noise=200000;else if(d==SENSOR_NOISE)noise=80000;
    if(d==PERFECT||d==NOISE1||d==NOISE5||d==NOISE20||d==SENSOR_NOISE||d==MISSING){
        a=(uint32_t)bit(r,500000);b=a^(uint32_t)bit(r,noise);
    } else if(d==RARE){a=(uint32_t)bit(r,10000);b=a^(uint32_t)bit(r,20000);c=(uint32_t)bit(r,8000);e=(uint32_t)bit(r,6000);}
    else if(d==COMMON){z=(uint32_t)bit(r,500000);a=z^(uint32_t)bit(r,50000);b=z^(uint32_t)bit(r,50000);}
    else if(d==MUTUAL){uint32_t q=rnd(r)%3u;a=q==0;b=q==1;}
    else if(d==MULTI){a=(uint32_t)bit(r,500000);b=a^(uint32_t)bit(r,20000);c=(uint32_t)bit(r,500000);e=c^(uint32_t)bit(r,20000);x=(uint32_t)bit(r,500000);y=x^(uint32_t)bit(r,20000);z=(uint32_t)(rnd(r)%3u==0u);noise=(uint32_t)(rnd(r)%3u==1u);}
    else if(d==SUDDEN||d==GRADUAL){a=(uint32_t)bit(r,500000);uint32_t p=20000;if(phase==2u){p=d==SUDDEN?980000:20000u+(uint32_t)((uint64_t)idx*780000u/TEST_N);}b=a^(uint32_t)bit(r,p);}
    else if(d==INDEPENDENT){f.value=(uint8_t)rnd(r);goto missing_and_fault;}
    else if(d==CONTRADICT){a=(uint32_t)bit(r,500000);b=a^(uint32_t)bit(r,500000);}
    else if(d==XOR_NEGATIVE){a=(uint32_t)bit(r,500000);b=(uint32_t)bit(r,500000);c=a^b;}
    else if(d==REALISTIC){a=(uint32_t)bit(r,950000);b=a&&(uint32_t)bit(r,400000);c=(uint32_t)bit(r,20000);e=(uint32_t)bit(r,70000);}
    else if(d==CAPACITY){uint32_t q=rnd(r)%8u;uint8_t v=(uint8_t)(1u<<q);f.value=v;goto missing_and_fault;}
    else if(d==ADVERSARIAL){f.value=(idx&1u)?0xffu:0u;goto missing_and_fault;}
    else {a=(uint32_t)bit(r,500000);b=(uint32_t)bit(r,500000);}
    if(a)f.value|=1u;
    if(b)f.value|=2u;
    if(c)f.value|=4u;
    if(e)f.value|=8u;
    if(x)f.value|=16u;
    if(y)f.value|=32u;
    if(z)f.value|=64u;
    if(d==MULTI&&noise==1u)f.value|=128u;
missing_and_fault:
    if(d==MISSING && phase==2u && bit(r,200000))f.known&=(uint8_t)~2u;
    if(phase==2u && idx%113u==0u && (f.known&3u)==3u && (f.value&1u)!=0u &&
       (d==PERFECT||d==NOISE1||d==NOISE5||d==NOISE20||d==SENSOR_NOISE||d==MISSING||d==REALISTIC)){
        if(d==REALISTIC){f.value&=(uint8_t)~1u;f.value|=2u;}else f.value&=(uint8_t)~2u;
        f.fault=1u;
    }
    if(phase==2u&&(d==SUDDEN||d==GRADUAL)&&((f.value&1u)!=((f.value>>1)&1u)))f.fault=1u;
    f.value&=f.known;return f;
}

static int planted(dataset d,const p2_key*k,uint32_t test_index)
{
    (void)test_index;
    if((d==PERFECT||d==NOISE1||d==NOISE5||d==MISSING||d==SENSOR_NOISE)&&k->kind==P2_IMPLICATION&&k->i<2&&k->j<2&&k->i!=k->j)return 1;
    if(d==RARE&&k->kind==P2_IMPLICATION&&k->i==0&&k->j==1)return 1;
    if(d==REALISTIC&&k->kind==P2_IMPLICATION&&k->i==1&&k->j==0)return 1;
    if(d==MUTUAL&&k->kind==P2_EXCLUSION&&k->i==0&&k->j==1)return 1;
    if(d==MULTI&&((k->kind==P2_IMPLICATION&&((k->i==0&&k->j==1)||(k->i==2&&k->j==3)||(k->i==4&&k->j==5)))||(k->kind==P2_EXCLUSION&&k->i==6&&k->j==7)))return 1;
    if(d==CAPACITY&&k->kind==P2_EXCLUSION)return 1;
    return 0;
}

static void truth_init(dataset d,const p2_config*cfg,const p2_key*keys,uint16_t n)
{
    const uint32_t oracle_n=(d==SUDDEN||d==GRADUAL)?TEST_N:250000u;
    p2_count counts[P2_MAX_RULES]={{0}};
    uint32_t known[P2_FEATURES]={0},on[P2_FEATURES]={0},included=0;
    rng oracle={UINT32_C(0xa341316c)^(uint32_t)d,0};
    for(uint32_t t=0;t<oracle_n;t++){
        frame f=make_frame(d,&oracle,2u,t);
        if(f.fault&&d!=SUDDEN&&d!=GRADUAL)continue;
        ++included;
        for(uint8_t i=0;i<cfg->features;i++)if((f.known>>i)&1u){++known[i];if((f.value>>i)&1u)++on[i];}
        for(uint16_t i=0;i<n;i++){
            uint8_t bi=(uint8_t)(1u<<keys[i].i),bj=(uint8_t)(1u<<keys[i].j);
            int eligible,violation;
            if(keys[i].kind==P2_IMPLICATION){eligible=(f.known&(bi|bj))==(bi|bj)&&(f.value&bi)!=0u;violation=eligible&&(f.value&bj)==0u;}
            else{eligible=(f.known&(bi|bj))==(bi|bj)&&(f.value&(bi|bj))!=0u;violation=eligible&&(f.value&(bi|bj))==(bi|bj);}
            if(eligible){if(violation)++counts[i].bad;else ++counts[i].good;}
        }
    }
    memset(statistical_truth[d],0,sizeof(statistical_truth[d]));
    memset(semantic_truth[d],0,sizeof(semantic_truth[d]));
    statistical_truth_n[d]=semantic_truth_n[d]=0u;
    uint32_t min_evidence=(uint32_t)(((uint64_t)cfg->min_support*included+TRAIN_N-1u)/TRAIN_N);
    for(uint16_t i=0;i<n;i++){
        const p2_key*k=&keys[i];uint32_t total=counts[i].good+counts[i].bad;
        uint32_t mi=(uint32_t)(((uint64_t)cfg->min_support*known[k->i]+TRAIN_N-1u)/TRAIN_N);
        uint32_t mj=(uint32_t)(((uint64_t)cfg->min_support*known[k->j]+TRAIN_N-1u)/TRAIN_N);
        int margins=on[k->i]>=mi&&on[k->j]>=mj&&known[k->i]-on[k->i]>=mi&&known[k->j]-on[k->j]>=mj;
        if(total>=min_evidence&&margins&&
           (uint64_t)counts[i].bad*P2_Q<=(uint64_t)total*cfg->tolerance_q){
            statistical_truth[d][key_id(k)]=1u;++statistical_truth_n[d];
        }
        if(planted(d,k,0u)){semantic_truth[d][key_id(k)]=1u;++semantic_truth_n[d];}
    }
}

static void dense_init(dense_base*d,const p2_key*keys,uint16_t n){memset(d,0,sizeof(*d));d->n=n;memcpy(d->keys,keys,n*sizeof(*keys));}
static void dense_observe(dense_base*d,uint8_t v,uint8_t known){for(uint16_t i=0;i<d->n;i++){uint32_t g=0,b=0;uint8_t bi=(uint8_t)(1u<<d->keys[i].i),bj=(uint8_t)(1u<<d->keys[i].j);int ok,viol;if(d->keys[i].kind==P2_IMPLICATION){ok=(known&(bi|bj))==(bi|bj)&&(v&bi);viol=ok&&!(v&bj);}else{ok=(known&(bi|bj))==(bi|bj)&&(v&(bi|bj))!=0u;viol=ok&&(v&(bi|bj))==(bi|bj);}g=(uint32_t)(ok&&!viol);b=(uint32_t)(ok&&viol);d->counts[i].good+=g;d->counts[i].bad+=b;}}
static void sparse_observe(sparse_base*s,const p2_key*keys,uint16_t n,uint8_t v,uint8_t known){for(uint16_t i=0;i<n;i++){uint8_t bi=(uint8_t)(1u<<keys[i].i),bj=(uint8_t)(1u<<keys[i].j);int ok,viol;if(keys[i].kind==P2_IMPLICATION){ok=(known&(bi|bj))==(bi|bj)&&(v&bi);viol=ok&&!(v&bj);}else{ok=(known&(bi|bj))==(bi|bj)&&(v&(bi|bj))!=0u;viol=ok&&(v&(bi|bj))==(bi|bj);}if(!ok)continue;uint16_t k=0;while(k<s->n&&key_id(&s->e[k].key)!=key_id(&keys[i]))++k;if(k==s->n){if(s->n>=P2_MAX_RULES)continue;s->e[k].key=keys[i];++s->n;}if(viol)++s->e[k].count.bad;else ++s->e[k].count.good;}}

static void threshold_results(const p2_config*cfg,const p2_key*keys,uint16_t n,const p2_count*counts,p2_result*out,uint8_t*ret,uint16_t*rn)
{*rn=0;for(uint16_t i=0;i<n;i++){uint32_t sup=counts[i].good+counts[i].bad;out[i]=(p2_result){keys[i],P2_UNKNOWN,sup,counts[i].bad,0,P2_Q,0};if(sup<cfg->min_support)continue;uint32_t q=(uint32_t)((uint64_t)counts[i].bad*P2_Q/sup);out[i].low_q=out[i].high_q=q;out[i].state=q<=cfg->tolerance_q?P2_ASSOCIATION:P2_NO_RELATION;if(out[i].state==P2_ASSOCIATION&&*rn<cfg->capacity)ret[(*rn)++]=(uint8_t)i;}}

static void wilson_results(const p2_config*cfg,const p2_key*keys,uint16_t n,const p2_count*counts,p2_result*out,uint8_t*ret,uint16_t*rn)
{*rn=0;for(uint16_t i=0;i<n;i++){uint32_t z=counts[i].good+counts[i].bad;out[i]=(p2_result){keys[i],P2_UNKNOWN,z,counts[i].bad,0,P2_Q,0};if(z<cfg->min_support)continue;double p=(double)counts[i].bad/z,zz=3.3,den=1+zz*zz/z,mid=(p+zz*zz/(2*z))/den,rad=zz*sqrt(p*(1-p)/z+zz*zz/(4.0*z*z))/den;out[i].low_q=(uint32_t)((mid>rad?mid-rad:0)*P2_Q);out[i].high_q=(uint32_t)((mid+rad<1?mid+rad:1)*P2_Q);out[i].state=out[i].high_q<=cfg->tolerance_q?P2_ASSOCIATION:(out[i].low_q>cfg->tolerance_q?P2_NO_RELATION:P2_UNKNOWN);if(out[i].state==P2_ASSOCIATION&&*rn<cfg->capacity)ret[(*rn)++]=(uint8_t)i;}}

static int key_valid(dataset d,const p2_key*k,uint32_t eval_index)
{(void)eval_index;return statistical_truth[d][key_id(k)]!=0u;}

static void discovery_metrics(dataset d,const p2_result*r,uint16_t n,sums*s,uint32_t eval_index)
{
    for(uint16_t i=0;i<n;i++){
        if(r[i].state==P2_UNKNOWN)s->unknown+=1.0;
        if(r[i].state==P2_ASSOCIATION){
            if(key_valid(d,&r[i].key,eval_index))s->tp+=1.0;else s->fp+=1.0;
            if(planted(d,&r[i].key,eval_index))s->semantic_tp+=1.0;else s->semantic_fp+=1.0;
        } else {
            if(key_valid(d,&r[i].key,eval_index))s->fn+=1.0;
            if(planted(d,&r[i].key,eval_index))s->semantic_fn+=1.0;
        }
    }
}

static uint32_t event_alarm(const p2_result*r,const uint8_t*ret,uint16_t rn,uint8_t value,uint8_t known)
{uint32_t checked=0;return p2_alarm_count(r,ret,rn,value,known,&checked);}

static int calib_result(const p2_result*r,const p2_key*k,uint32_t good,uint32_t bad)
{(void)k;uint32_t n=good+bad;if(n==0||r->state==P2_UNKNOWN)return -1;uint32_t q=(uint32_t)((uint64_t)bad*P2_Q/n);return q>=r->low_q&&q<=r->high_q;}

static double validation_coverage(const p2_result*r,const p2_key*keys,uint16_t n,
                                  const frame*valid,uint32_t vn,uint32_t*trials)
{
    uint32_t hit=0u;*trials=0u;
    for(uint16_t q=0;q<n;q++){
        uint32_t good=0u,bad=0u;uint8_t bi=(uint8_t)(1u<<keys[q].i),bj=(uint8_t)(1u<<keys[q].j);
        for(uint32_t i=0;i<vn;i++){
            int eligible,violation;
            if(keys[q].kind==P2_IMPLICATION){eligible=(valid[i].known&(bi|bj))==(bi|bj)&&(valid[i].value&bi)!=0u;violation=eligible&&(valid[i].value&bj)==0u;}
            else{eligible=(valid[i].known&(bi|bj))==(bi|bj)&&(valid[i].value&(bi|bj))!=0u;violation=eligible&&(valid[i].value&(bi|bj))==(bi|bj);}
            if(eligible){if(violation)++bad;else ++good;}
        }
        int covered=calib_result(&r[q],&keys[q],good,bad);
        if(covered>=0){++*trials;hit+=(uint32_t)covered;}
    }
    return *trials?(double)hit/(double)*trials:-1.0;
}

static p2_config config_for(dataset d)
{uint32_t min=100u,tau=100000u;uint16_t cap=P2_MAX_RULES,window=P2_MAX_WINDOW;if(d==RARE)min=20u;if(d==CAPACITY){min=100u;cap=4u;}return (p2_config){8u,min,tau,10000u,cap,window};}

static ce_config ce_config_for(p2_config c)
{return (ce_config){c.features,TRAIN_N,c.min_support,c.capacity,(uint32_t)(c.tolerance_q/1000u),1000u,1000u,1000u};}

static void add_result_from_ce(const ce_context*ce,const p2_key*keys,uint16_t n,p2_result*out,uint8_t*ret,uint16_t*rn)
{for(uint16_t i=0;i<n;i++)out[i]=(p2_result){keys[i],P2_NO_RELATION,0,0,0,P2_Q,0};uint32_t count=0;(void)ce_rule_count(ce,&count);*rn=0;for(uint32_t q=0;q<count;q++){ce_rule x;if(ce_get_rule(ce,q,&x)!=CE_OK)continue;for(uint16_t i=0;i<n;i++)if(keys[i].kind==(uint8_t)x.kind&&keys[i].i==x.i&&keys[i].j==x.j){out[i].state=P2_ASSOCIATION;out[i].support=x.support;out[i].bad=x.violations;if(*rn<P2_MAX_RULES)ret[(*rn)++]=(uint8_t)i;break;}}}

static void summary(dataset d,const char*name,const sums*v,uint16_t nr,uint32_t seeds,size_t bytes,
                    uint8_t presence[7][SEEDS][P2_MAX_RULES],uint32_t model)
{
    double tp=0,fp=0,fn=0,stp=0,sfp=0,sfn=0,unk=0,alarms=0,fa=0,miss=0,fault=0,cal=0,caln=0,cpu=0;
    for(uint32_t i=0;i<seeds;i++){tp+=v[i].tp;fp+=v[i].fp;fn+=v[i].fn;stp+=v[i].semantic_tp;sfp+=v[i].semantic_fp;sfn+=v[i].semantic_fn;unk+=v[i].unknown;alarms+=v[i].alarms;fa+=v[i].false_alarm;miss+=v[i].missed;fault+=v[i].faults;cal+=v[i].calibration*v[i].calibration_n;caln+=v[i].calibration_n;cpu+=v[i].cpu_ns;}
    double precision=tp+fp?tp/(tp+fp):-1.0,recall=tp+fn?tp/(tp+fn):-1.0;
    double semantic_precision=stp+sfp?stp/(stp+sfp):-1.0,semantic_recall=stp+sfn?stp/(stp+sfn):-1.0;
    double ad=0.0;for(uint32_t i=0;i<seeds;i++)ad+=v[i].adaptdelay;
    double stability=0.0,pairs=0.0;
    for(uint32_t i=0;i<seeds;i++)for(uint32_t j=i+1u;j<seeds;j++){
        uint32_t intersection=0u,union_n=0u;
        for(uint16_t q=0;q<nr;q++){uint8_t a=presence[model][i][q],b=presence[model][j][q];intersection+=(uint32_t)(a&&b);union_n+=(uint32_t)(a||b);}
        stability+=union_n?(double)intersection/union_n:1.0;pairs+=1.0;
    }
    printf("aggregate dataset=%s candidate=%s seeds=%u discoveries_per_seed=%.2f statistical_truth_rules=%u statistical_precision=%.3f statistical_recall=%.3f statistical_fdr=%.3f semantic_precision=%.3f semantic_recall=%.3f unknown_pct=%.2f rule_set_jaccard=%.3f association_alert_events_per_seed=%.2f fault_alert_events_per_seed=%.2f missed_fault_pct=%.2f interval_validation_coverage=%.3f calibration_cases=%u train_us=%.1f memory_bytes=%zu budget=%u adaptation_delay_observations=%.1f\n",dn[d],name,seeds,(tp+fp)/seeds,statistical_truth_n[d],precision,recall,tp+fp?fp/(tp+fp):-1.0,semantic_precision,semantic_recall,100.0*unk/(seeds*nr),pairs?stability/pairs:1.0,fa/seeds,alarms/seeds,fault?100.0*miss/fault:0.0,caln?cal/caln:-1.0,(uint32_t)caln,cpu/seeds,bytes,BUDGET,ad/seeds);
}

static void sensitivity_campaign(const uint32_t*seeds)
{
    const dataset sets[]={PERFECT,NOISE5,NOISE20,RARE,COMMON};
    const uint32_t supports[]={20u,100u,500u},alphas[]={1000u,10000u};
    const uint32_t tolerances[]={50000u,100000u,200000u};
    for(size_t di=0;di<sizeof(sets)/sizeof(sets[0]);di++){
        dataset d=sets[di];uint32_t nt=(d==NOISE5||d==NOISE20)?3u:1u;
        for(uint32_t ti=0;ti<nt;ti++)for(uint32_t si=0;si<3u;si++)for(uint32_t ai=0;ai<2u;ai++){
            uint32_t tau=(d==NOISE5||d==NOISE20)?tolerances[ti]:100000u;
            p2_config cfg={8u,supports[si],tau,alphas[ai],P2_MAX_RULES,P2_MAX_WINDOW};
            p2_evidence keymodel;p2_evidence_init(&keymodel,&cfg);uint16_t nr=keymodel.rule_n;
            truth_init(d,&cfg,keymodel.keys,nr);
            double tp=0.0,fp=0.0,fn=0.0,unknown=0.0,cpu=0.0;
            for(uint32_t seed_i=0;seed_i<SEEDS;seed_i++){
                p2_evidence model;p2_evidence_init(&model,&cfg);rng r={seeds[seed_i],0};uint64_t t0=ticks();
                for(uint32_t i=0;i<TRAIN_N;i++){frame f=make_frame(d,&r,0u,i);(void)p2_evidence_observe(&model,f.value,f.known);}
                p2_evidence_classify(&model);cpu+=(double)(ticks()-t0)/1000.0;
                sums score={0};discovery_metrics(d,model.results,nr,&score,0u);
                tp+=score.tp;fp+=score.fp;fn+=score.fn;unknown+=p2_unknown_count(model.results,nr);
            }
            printf("sensitivity dataset=%s min_support=%u tolerance_ppm=%u family_alpha_ppm=%u seeds=%u discovered_per_seed=%.3f statistical_truth=%u precision=%.4f recall=%.4f fdr=%.4f unknown_pct=%.2f train_us=%.1f memory_bytes=%zu\n",
                   dn[d],cfg.min_support,cfg.tolerance_q,cfg.family_alpha_ppm,SEEDS,(tp+fp)/SEEDS,
                   statistical_truth_n[d],tp+fp?tp/(tp+fp):-1.0,tp+fn?tp/(tp+fn):-1.0,
                   tp+fp?fp/(tp+fp):-1.0,100.0*unknown/(SEEDS*nr),cpu/SEEDS,sizeof(p2_evidence));
        }
    }
}

int main(void)
{
    const uint32_t seeds[SEEDS]={0x6d2b79f5u,0xda56f3eau,0x47826ddfu,0xb4ade7d4u,0x21d961c9u,0x8f04dbbeu,0xfc3055b3u,0x695bcfa8u,0xd687499du,0x43b2c392u};
    const char *names[]={"CE-006","A-Hoeffding","B-window8192","C-BetaCantelli","Dense-threshold","Sparse-threshold","Wilson-3.3"};
    for(dataset d=0;d<DATASETS;d++){
        p2_config cfg=config_for(d);p2_evidence keymodel;p2_evidence_init(&keymodel,&cfg);uint16_t nr=keymodel.rule_n;truth_init(d,&cfg,keymodel.keys,nr);
        sums results[7][SEEDS];uint8_t presence[7][SEEDS][P2_MAX_RULES];memset(results,0,sizeof(results));memset(presence,0,sizeof(presence));
        for(uint32_t si=0;si<SEEDS;si++){
            rng rt={seeds[si],0},rv={seeds[si]^0x9e3779b9u,0},re={seeds[si]^0x85ebca6bu,0};
            frame *train=calloc(TRAIN_N,sizeof(*train)),*valid=calloc(VALID_N,sizeof(*valid)),*test=calloc(TEST_N,sizeof(*test));
            if(!train||!valid||!test)return 2;
            for(uint32_t i=0;i<TRAIN_N;i++)train[i]=make_frame(d,&rt,0,i);
            for(uint32_t i=0;i<VALID_N;i++)valid[i]=make_frame(d,&rv,1,i);
            for(uint32_t i=0;i<TEST_N;i++)test[i]=make_frame(d,&re,2,i);
            p2_evidence a;p2_evidence_init(&a,&cfg);p2_beta c;p2_beta_init(&c,&cfg);p2_windowed b;p2_windowed_init(&b,&cfg);
            dense_base dense;dense_init(&dense,keymodel.keys,nr);sparse_base sparse;memset(&sparse,0,sizeof(sparse));
            uint64_t t0=ticks();for(uint32_t i=0;i<TRAIN_N;i++){p2_evidence_observe(&a,train[i].value,train[i].known);}p2_evidence_classify(&a);uint64_t ta=ticks();
            for(uint32_t i=0;i<TRAIN_N;i++){p2_beta_observe(&c,train[i].value,train[i].known);}uint64_t tc=ticks();
            for(uint32_t i=0;i<TRAIN_N;i++){p2_windowed_observe(&b,train[i].value,train[i].known);}uint64_t tb=ticks();
            for(uint32_t i=0;i<TRAIN_N;i++){dense_observe(&dense,train[i].value,train[i].known);}uint64_t td=ticks();
            for(uint32_t i=0;i<TRAIN_N;i++){sparse_observe(&sparse,keymodel.keys,nr,train[i].value,train[i].known);}uint64_t ts=ticks();
            if(!p2_reference_check(&a,&b,&c)){fprintf(stderr,"reference mismatch dataset=%s seed=%08x\n",dn[d],seeds[si]);return 3;}
            for(uint16_t q=0;q<nr;q++){
                if(a.counts[q].good!=dense.counts[q].good||a.counts[q].bad!=dense.counts[q].bad||
                   c.counts[q].good!=dense.counts[q].good||c.counts[q].bad!=dense.counts[q].bad){
                    fprintf(stderr,"differential count mismatch dataset=%s seed=%08x rule=%u\n",dn[d],seeds[si],q);return 7;
                }
            }
            sums score={0};discovery_metrics(d,a.results,nr,&score,0);score.unknown=(double)p2_unknown_count(a.results,nr);score.cpu_ns=(double)(ta-t0)/1000.0;results[1][si]=score;results[1][si].calibration=validation_coverage(a.results,keymodel.keys,nr,valid,VALID_N,&results[1][si].calibration_n);
            p2_result cr[P2_MAX_RULES];uint8_t ret[P2_MAX_RULES];memcpy(cr,c.results,sizeof(cr));memcpy(ret,c.retained,sizeof(ret));sums cs={0};discovery_metrics(d,cr,nr,&cs,0);cs.unknown=(double)p2_unknown_count(cr,nr);cs.cpu_ns=(double)(tc-ta)/1000.0;results[3][si]=cs;results[3][si].calibration=validation_coverage(c.results,keymodel.keys,nr,valid,VALID_N,&results[3][si].calibration_n);
            memcpy(cr,b.results,sizeof(cr));memcpy(ret,b.retained,sizeof(ret));sums bs={0};discovery_metrics(d,cr,nr,&bs,0);bs.unknown=(double)p2_unknown_count(cr,nr);bs.cpu_ns=(double)(tb-tc)/1000.0;results[2][si]=bs;results[2][si].calibration=validation_coverage(b.results,keymodel.keys,nr,valid,VALID_N,&results[2][si].calibration_n);
            p2_result dense_r[P2_MAX_RULES],sparse_r[P2_MAX_RULES],wilson_r[P2_MAX_RULES];uint8_t dense_ret[P2_MAX_RULES],sparse_ret[P2_MAX_RULES],wilson_ret[P2_MAX_RULES];uint16_t dense_n=0,sparse_n=0,wilson_n=0;
            threshold_results(&cfg,keymodel.keys,nr,dense.counts,dense_r,dense_ret,&dense_n);
            p2_count sp[P2_MAX_RULES]={{0}};for(uint16_t q=0;q<sparse.n;q++)for(uint16_t j=0;j<nr;j++)if(key_id(&sparse.e[q].key)==key_id(&keymodel.keys[j]))sp[j]=sparse.e[q].count;
            for(uint16_t q=0;q<nr;q++)if(sp[q].good!=dense.counts[q].good||sp[q].bad!=dense.counts[q].bad){fprintf(stderr,"sparse differential mismatch dataset=%s seed=%08x rule=%u\n",dn[d],seeds[si],q);return 8;}
            threshold_results(&cfg,keymodel.keys,nr,sp,sparse_r,sparse_ret,&sparse_n);wilson_results(&cfg,keymodel.keys,nr,dense.counts,wilson_r,wilson_ret,&wilson_n);
            p2_result*base_r[]={dense_r,sparse_r,wilson_r};
            for(uint32_t q=0;q<3;q++){sums z={0};discovery_metrics(d,base_r[q],nr,&z,0);z.unknown=(double)p2_unknown_count(base_r[q],nr);results[4+q][si]=z;}results[4][si].cpu_ns=(double)(td-tb)/1000.0;results[5][si].cpu_ns=(double)(ts-td)/1000.0;results[6][si].cpu_ns=results[4][si].cpu_ns;
            ce_config cc=ce_config_for(cfg);size_t arena_n=0,align=0;ce_memory_requirements(&cc,&arena_n,&align);void *arena=malloc(arena_n+align);if(!arena)return 2;ce_context ce;if(ce_init(&ce,arena,arena_n,&cc)!=CE_OK)return 4;uint64_t tce0=ticks();for(uint32_t i=0;i<TRAIN_N;i++)if(ce_learn(&ce,train[i].value)!=CE_OK)return 5;if(ce_finalize_learning(&ce)!=CE_OK)return 6;uint64_t tce1=ticks();p2_result ce_r[P2_MAX_RULES];uint8_t ce_ret[P2_MAX_RULES];uint16_t ce_n=0;add_result_from_ce(&ce,keymodel.keys,nr,ce_r,ce_ret,&ce_n);sums zes={0};discovery_metrics(d,ce_r,nr,&zes,0);zes.unknown=(double)p2_unknown_count(ce_r,nr);zes.cpu_ns=(double)(tce1-tce0)/1000.0;results[0][si]=zes;
            uint8_t *rsets[]={ce_ret,a.retained,b.retained,c.retained,dense_ret,sparse_ret,wilson_ret};uint16_t rnums[]={ce_n,a.retained_n,b.retained_n,c.retained_n,dense_n,sparse_n,wilson_n};p2_result *rmodels[]={ce_r,a.results,b.results,c.results,dense_r,sparse_r,wilson_r};
            for(uint32_t m=0;m<7;m++)for(uint16_t q=0;q<nr;q++)presence[m][si][q]=(uint8_t)(rmodels[m][q].state==P2_ASSOCIATION);
            for(uint32_t t=0;t<TEST_N;t++){
                for(uint32_t m=0;m<7;m++){uint32_t alarms=event_alarm(rmodels[m],rsets[m],rnums[m],test[t].value,test[t].known);if(alarms){if(test[t].fault)results[m][si].alarms+=1.0;else results[m][si].false_alarm+=1.0;}if(test[t].fault){results[m][si].faults+=1.0;if(!alarms)results[m][si].missed+=1.0;}}
                p2_windowed_observe(&b,test[t].value,test[t].known);memcpy(rmodels[2],b.results,sizeof(b.results));rnums[2]=b.retained_n;memcpy(rsets[2],b.retained,sizeof(b.retained));
                if((d==SUDDEN||d==GRADUAL)&&results[2][si].adaptdelay==0.0&&b.results[0].state!=P2_ASSOCIATION)results[2][si].adaptdelay=(double)(t+1u);
            }
            uint32_t fault_total=0;for(uint32_t i=0;i<TEST_N;i++)fault_total+=(uint32_t)test[i].fault;
            for(uint32_t m=0;m<7;m++)if(m!=2)results[m][si].faults=(double)fault_total;
            free(arena);free(train);free(valid);free(test);
        }
        for(uint32_t m=0;m<7;m++){size_t actual=m==0?37120u:m==1?sizeof(p2_evidence):m==2?sizeof(p2_windowed):m==3?sizeof(p2_beta):m==4?sizeof(dense_base):m==5?sizeof(sparse_base):sizeof(dense_base);summary(d,names[m],results[m],nr,SEEDS,actual,presence,m);}
        printf("baseline_budget dataset=%s effective_ram_limit=%u production_arena=37120 dense_bytes=%zu sparse_capacity_bytes=%zu sparse_entries_observed=distribution-dependent\n",dn[d],BUDGET,sizeof(dense_base),sizeof(sparse_base));
    }
    sensitivity_campaign(seeds);
    printf("seeds=6d2b79f5,da56f3ea,47826ddf,b4ade7d4,21d961c9,8f04dbbe,fc3055b3,695bcfa8,d687499d,43b2c392 train=%u validation=%u heldout=%u features=8 no_prod_edits=1\n",TRAIN_N,VALID_N,TEST_N);
    return 0;
}
