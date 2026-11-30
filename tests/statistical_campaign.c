#include "constraint_engine.h"
#include <assert.h>
#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

typedef enum { PERFECT, NOISE_1, NOISE_5, NOISE_20, MUTUAL, INDEPENDENT, RARE, COMMON_CAUSE, DRIFT, ADVERSARIAL } dataset;
typedef struct {uint32_t seed,state,index;} stream;
typedef struct {uint64_t mask;uint32_t observed[4],pair[4][4],total;} dense;
typedef struct {double precision,recall,alarm_precision,alarm_recall,frequency_precision,frequency_recall,engine_seconds,frequency_scan_seconds;uint32_t fp_rules,qualifying,dropped,false_alarms,missed_violations,rule_mask;size_t arena_bytes;} score;
static uint64_t now_ns(void){struct timespec t;assert(timespec_get(&t,TIME_UTC)==TIME_UTC);return (uint64_t)t.tv_sec*UINT64_C(1000000000)+(uint64_t)t.tv_nsec;}
static uint32_t random32(stream*s){uint32_t x=s->state;x^=x<<13;x^=x>>17;x^=x<<5;s->state=x;return x;}
static uint64_t sample(stream*s,dataset d,int heldout,uint32_t noise){uint32_t i=s->index++,r=random32(s);uint32_t a,b,c=(random32(s)%100u)<35u,e=(random32(s)%100u)<45u;uint64_t m=0;switch(d){case PERFECT:case NOISE_1:case NOISE_5:case NOISE_20: a=r&1u;b=a^((random32(s)%100u)<noise);break;case MUTUAL:{uint32_t k=r%3u;a=k==0;b=k==1;break;}case INDEPENDENT:a=r&1u;b=(random32(s)&1u);break;case RARE:a=((i+s->seed)%100u)==0;b=a;c=((i+3u*s->seed)%113u)==0;e=((i+5u*s->seed)%127u)==0;break;case COMMON_CAUSE:{uint32_t z=r&1u;a=z^((random32(s)%100u)<10u);b=z^((random32(s)%100u)<10u);break;}case DRIFT:a=r&1u;b=heldout?!a:a;break;default:m=(i&1u)?15u:0u;return m;}if(a)m|=1u;if(b)m|=2u;if(c)m|=4u;if(e)m|=8u;return m;}
static int is_target(dataset d,ce_rule_kind kind,uint32_t i,uint32_t j){if((d==PERFECT||d==NOISE_1||d==NOISE_5||d==NOISE_20||d==RARE||d==DRIFT)&&kind==CE_RULE_IMPLICATION&&i<2&&j<2&&i!=j)return 1;if(d==MUTUAL&&kind==CE_RULE_EXCLUSION&&i==0&&j==1)return 1;if(d==ADVERSARIAL&&kind==CE_RULE_IMPLICATION&&i<4&&j<4&&i!=j)return 1;return 0;}
static uint32_t targets(dataset d){if(d==PERFECT||d==NOISE_1||d==NOISE_5||d==NOISE_20||d==RARE||d==DRIFT)return 2;if(d==MUTUAL)return 1;if(d==ADVERSARIAL)return 12;return 0;}
static int rule_violated(const ce_rule*r,uint64_t m){int a=(int)((m>>r->i)&1u),b=(int)((m>>r->j)&1u);return r->kind==CE_RULE_IMPLICATION?(a&&!b):(a&&b);}
static void dense_add(dense*d,uint32_t n,uint64_t m){d->mask=m;for(uint32_t i=0;i<n;i++)if((m>>i)&1u){d->observed[i]++;for(uint32_t j=i+1;j<n;j++)if((m>>j)&1u)d->pair[i][j]++;}d->total++;}
static ce_config config_for(dataset d,uint32_t noise){uint32_t vn=0,vd=1,cn=0,cd=1,support=100;if(noise==1){vn=5;vd=100;}else if(noise==5){vn=12;vd=100;}else if(noise==20){vn=30;vd=100;}if(d==RARE)support=30;if(d==COMMON_CAUSE){vn=25;vd=100;}if(d==INDEPENDENT){vn=10;vd=100;cn=2;cd=100;}if(d==RARE){cn=1;cd=100;}return (ce_config){4,10000,support,64,vn,vd,cn,cd};}
static score run_one(dataset d,uint32_t seed,uint32_t noise){ce_config cfg=config_for(d,noise);size_t arena_bytes=0,align=0;assert(ce_memory_requirements(&cfg,&arena_bytes,&align)==CE_OK);void*arena=malloc(arena_bytes+align);assert(arena);ce_context model;assert(ce_init(&model,arena,arena_bytes,&cfg)==CE_OK);dense ref={0};stream tr={seed,seed^0x9e3779b9u,0},ev={seed+0x51ed270bu,(seed+0x51ed270bu)^0x85ebca6bu,0};if(!tr.state)tr.state=1;if(!ev.state)ev.state=1;uint64_t engine_begin=now_ns();for(uint32_t i=0;i<10000;i++){uint64_t m=sample(&tr,d,0,noise);assert(ce_learn(&model,m)==CE_OK);dense_add(&ref,4,m);}assert(ce_finalize_learning(&model)==CE_OK);ce_stats_t st;assert(ce_stats(&model,&st)==CE_OK);ce_rule rules[64];uint32_t nr=st.retained_count,correct=0,rule_mask=0;for(uint32_t i=0;i<nr;i++){assert(ce_get_rule(&model,i,&rules[i])==CE_OK);uint32_t bit=rules[i].kind==CE_RULE_IMPLICATION?rules[i].i*4u+rules[i].j:16u+rules[i].i*4u+rules[i].j;rule_mask|=UINT32_C(1)<<bit;if(is_target(d,rules[i].kind,rules[i].i,rules[i].j))correct++;}score out={0};out.precision=st.retained_count?(double)correct/st.retained_count:(targets(d)==0?1.0:0.0);out.recall=targets(d)?(double)correct/targets(d):-1.0;out.fp_rules=st.retained_count-correct;out.qualifying=st.qualifying_count;out.dropped=st.dropped_count;out.rule_mask=rule_mask;out.arena_bytes=arena_bytes;out.engine_seconds=(double)(now_ns()-engine_begin)/1e9;
/* Independent dense-frequency baseline uses the same evidence and thresholds, with no retention cap. */
uint32_t baseline_qual=0,baseline_correct=0;uint64_t frequency_begin=now_ns();for(uint32_t i=0;i<4;i++)for(uint32_t j=0;j<4;j++)if(i!=j){uint32_t a=ref.observed[i],p=i<j?ref.pair[i][j]:ref.pair[j][i];if(a>=cfg.min_support&&(uint64_t)(a-p)*cfg.max_violation_den<=(uint64_t)a*cfg.max_violation_num){baseline_qual++;if(is_target(d,CE_RULE_IMPLICATION,i,j))baseline_correct++;}}for(uint32_t i=0;i<4;i++)for(uint32_t j=i+1;j<4;j++){uint32_t p=ref.pair[i][j],s=ref.observed[i]<ref.observed[j]?ref.observed[i]:ref.observed[j];if(s>=cfg.min_support&&(uint64_t)p*cfg.max_cooccur_den<=(uint64_t)ref.total*cfg.max_cooccur_num){baseline_qual++;if(is_target(d,CE_RULE_EXCLUSION,i,j))baseline_correct++;}}out.frequency_scan_seconds=(double)(now_ns()-frequency_begin)/1e9;assert(baseline_qual==st.qualifying_count);out.frequency_precision=baseline_qual?(double)baseline_correct/baseline_qual:(targets(d)==0?1.0:0.0);out.frequency_recall=targets(d)?(double)baseline_correct/targets(d):-1.0;
uint64_t tp=0,fp=0,fn=0;ce_rule violations[64];uint64_t validation_begin=now_ns();for(uint32_t k=0;k<10000;k++){uint64_t m=sample(&ev,d,1,noise);size_t written=0,total=0;ce_status cs=ce_check(&model,m,violations,64,&written,&total);assert(cs==CE_OK&&written==total);uint8_t seen[4][4]={{0}};for(size_t z=0;z<written;z++){if(is_target(d,violations[z].kind,violations[z].i,violations[z].j))seen[violations[z].i][violations[z].j]=1;else fp++;}for(uint32_t i=0;i<4;i++)for(uint32_t j=0;j<4;j++)if(i!=j&&is_target(d,CE_RULE_IMPLICATION,i,j)){ce_rule t={CE_RULE_IMPLICATION,i,j,0,0};if(rule_violated(&t,m)){if(seen[i][j])tp++;else fn++;}}if(d==MUTUAL){ce_rule t={CE_RULE_EXCLUSION,0,1,0,0};if(rule_violated(&t,m)){if(seen[0][1])tp++;else fn++;}}}out.alarm_precision=(tp+fp)?(double)tp/(tp+fp):1.0;out.alarm_recall=(tp+fn)?(double)tp/(tp+fn):-1.0;out.false_alarms=(uint32_t)fp;out.missed_violations=(uint32_t)fn;out.engine_seconds+=(double)(now_ns()-validation_begin)/1e9;free(arena);return out;}
static void sensitivity_campaign(void){static const uint32_t supports[]={30,100,500},thresholds[]={0,5,15};for(unsigned a=0;a<3;a++)for(unsigned b=0;b<3;b++){double precision=0,recall=0;uint32_t fp=0;for(uint32_t k=0;k<10;k++){uint32_t seed=0xa341316cu*(k+1u);ce_config cfg={4,10000,supports[a],64,thresholds[b],100,0,1};size_t bytes=0,alignment=0;assert(ce_memory_requirements(&cfg,&bytes,&alignment)==CE_OK);void*arena=malloc(bytes+alignment);assert(arena);ce_context model;assert(ce_init(&model,arena,bytes,&cfg)==CE_OK);stream tr={seed,seed^0x9e3779b9u,0};if(!tr.state)tr.state=1;for(uint32_t i=0;i<10000;i++)assert(ce_learn(&model,sample(&tr,NOISE_5,0,5))==CE_OK);assert(ce_finalize_learning(&model)==CE_OK);uint32_t nr=0,correct=0;assert(ce_rule_count(&model,&nr)==CE_OK);for(uint32_t z=0;z<nr;z++){ce_rule r;assert(ce_get_rule(&model,z,&r)==CE_OK);if(is_target(NOISE_5,r.kind,r.i,r.j))correct++;}precision+=nr?(double)correct/nr:0.0;recall+=(double)correct/2.0;fp+=nr-correct;printf("sensitivity_seed support=%u threshold=%u seed=%08x retained=%u correct=%u false=%u\n",supports[a],thresholds[b],seed,nr,correct,nr-correct);free(arena);}printf("sensitivity aggregate support=%u threshold=%u seeds=10 precision=%.3f recall=%.3f false_rules_per_seed=%.2f\n",supports[a],thresholds[b],precision/10,recall/10,(double)fp/10);}}
static const char*name(dataset d){static const char*names[]={"perfect","noise_1pct","noise_5pct","noise_20pct","mutual_exclusion","independent","rare_imbalanced","common_cause","concept_drift","adversarial"};return names[(unsigned)d];}
static unsigned popcount32(uint32_t x){unsigned n=0;while(x){x&=x-1u;n++;}return n;}
int main(void)
{
    for (unsigned di = 0; di < 10; ++di) {
        dataset d = (dataset)di;
        uint32_t noise = d == NOISE_1 ? 1u : d == NOISE_5 ? 5u : d == NOISE_20 ? 20u : 0u;
        double precision = 0.0, recall = 0.0, alarm_precision = 0.0, alarm_recall = 0.0;
        double frequency_precision = 0.0, frequency_recall = 0.0, engine_cpu = 0.0, frequency_scan_cpu = 0.0;
        uint32_t false_rules = 0u, qualifying = 0u, dropped = 0u, valid_recall = 0u, valid_alarm_recall = 0u, valid_frequency_recall = 0u;
        uint64_t false_alarms = 0u, missed_violations = 0u;
        uint32_t rule_masks[10] = {0u};
        size_t arena_bytes = 0u;
        double precision_min = 1.0, precision_max = 0.0;
        for (uint32_t seed_index = 1; seed_index <= 10; ++seed_index) {
            uint32_t seed = UINT32_C(0x6d2b79f5) * seed_index;
            score result = run_one(d, seed, noise);
            rule_masks[seed_index - 1u] = result.rule_mask;
            precision += result.precision;
            if (result.recall >= 0.0) { recall += result.recall; valid_recall++; }
            alarm_precision += result.alarm_precision;
            if (result.alarm_recall >= 0.0) { alarm_recall += result.alarm_recall; valid_alarm_recall++; }
            frequency_precision += result.frequency_precision;
            if (result.frequency_recall >= 0.0) { frequency_recall += result.frequency_recall; valid_frequency_recall++; }
            false_rules += result.fp_rules;
            false_alarms += result.false_alarms;
            missed_violations += result.missed_violations;
            qualifying += result.qualifying;
            dropped += result.dropped;
            arena_bytes = result.arena_bytes;
            engine_cpu += result.engine_seconds;
            frequency_scan_cpu += result.frequency_scan_seconds;
            if (result.precision < precision_min) precision_min = result.precision;
            if (result.precision > precision_max) precision_max = result.precision;
            printf("seed dataset=%s seed=%08" PRIx32 " rule_p=%.3f rule_r=", name(d), seed, result.precision);
            if (result.recall < 0.0) printf("NA"); else printf("%.3f", result.recall);
            printf(" false_rules=%" PRIu32 " alarm_p=%.3f alarm_r=", result.fp_rules, result.alarm_precision);
            if (result.alarm_recall < 0.0) printf("NA"); else printf("%.3f", result.alarm_recall);
            printf(" frequency_p=%.3f frequency_r=", result.frequency_precision);
            if (result.frequency_recall < 0.0) printf("NA"); else printf("%.3f", result.frequency_recall);
            printf(" qualifying=%" PRIu32 " dropped=%" PRIu32 " false_alarms=%" PRIu32 " missed_violations=%" PRIu32 " engine_elapsed_s=%.6f frequency_candidate_scan_elapsed_us=%.3f\n",
                   result.qualifying, result.dropped, result.false_alarms, result.missed_violations,
                   result.engine_seconds, result.frequency_scan_seconds * 1e6);
        }
        double stability = 0.0;
        uint32_t stability_pairs = 0u;
        for (uint32_t i = 0u; i < 10u; ++i) {
            for (uint32_t j = i + 1u; j < 10u; ++j) {
                uint32_t union_mask = rule_masks[i] | rule_masks[j];
                uint32_t intersection_mask = rule_masks[i] & rule_masks[j];
                stability += union_mask ? (double)popcount32(intersection_mask) / popcount32(union_mask) : 1.0;
                stability_pairs++;
            }
        }
        printf("aggregate dataset=%s seeds=10 rule_precision=%.3f rule_recall=", name(d), precision / 10.0);
        if (valid_recall) printf("%.3f", recall / valid_recall); else printf("NA");
        printf(" false_rules_per_seed=%.2f alarm_precision=%.3f alarm_recall=", (double)false_rules / 10.0, alarm_precision / 10.0);
        if (valid_alarm_recall) printf("%.3f", alarm_recall / valid_alarm_recall); else printf("NA");
        printf(" frequency_precision=%.3f frequency_recall=", frequency_precision / 10.0);
        if (valid_frequency_recall) printf("%.3f", frequency_recall / valid_frequency_recall); else printf("NA");
        printf(" discovery_precision_range=[%.3f,%.3f] rule_stability_jaccard=%.3f dense_counter_ram=80 engine_arena=%zu qualifying_mean=%.1f dropped_mean=%.1f false_alarms_per_seed=%.2f missed_violations_per_seed=%.2f engine_elapsed_s_per_seed=%.6f frequency_candidate_scan_elapsed_us_per_seed=%.3f manual_oracle_rule_p=1.000 manual_oracle_rule_r=",
               precision_min, precision_max, stability / stability_pairs, arena_bytes, (double)qualifying / 10.0, (double)dropped / 10.0,
               (double)false_alarms / 10.0, (double)missed_violations / 10.0, engine_cpu / 10.0, frequency_scan_cpu * 1e5);
        if (targets(d)) printf("1.000"); else printf("NA");
        printf(" manual_oracle_alarm_precision=1.000 manual_oracle_alarm_recall=");
        if (valid_alarm_recall) printf("1.000"); else printf("NA");
        printf(" manual_oracle_rule_bytes=%zu manual_oracle_supervision=ground_truth_target_rules\n", sizeof(ce_rule) * (size_t)targets(d));
    }
    sensitivity_campaign();
    return 0;
}
