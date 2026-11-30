#include "reference.h"
#include <math.h>
#include <string.h>

static int close(uint32_t a, uint32_t b) { return a == b; }
static int expected_state(const p2_config *cfg, uint32_t good, uint32_t bad,
                         uint32_t tests, uint32_t *lo, uint32_t *hi)
{
    uint32_t n = good + bad;
    if (n < cfg->min_support) { *lo = 0u; *hi = P2_Q; return P2_UNKNOWN; }
    uint32_t mean = (uint32_t)llroundl((long double)bad * P2_Q / n);
    uint32_t k = (uint32_t)ceill(log2l(ceill((long double)2 * tests * P2_Q / cfg->family_alpha_ppm)));
    uint32_t radius = (uint32_t)ceill(sqrtl((long double)k * P2_Q * P2_Q / (2 * n)));
    *lo = mean > radius ? mean - radius : 0u;
    *hi = mean + radius < P2_Q ? mean + radius : P2_Q;
    return *hi <= cfg->tolerance_q ? P2_ASSOCIATION : (*lo > cfg->tolerance_q ? P2_NO_RELATION : P2_UNKNOWN);
}

static void add_ref(const p2_key *k, uint32_t *good, uint32_t *bad, uint8_t v, uint8_t known)
{
    uint8_t bi=(uint8_t)(1u<<k->i),bj=(uint8_t)(1u<<k->j);
    int eligible,viol;
    if(k->kind==P2_IMPLICATION){eligible=(known&(bi|bj))==(bi|bj)&&(v&bi);viol=eligible&&!(v&bj);}
    else{eligible=(known&(bi|bj))==(bi|bj)&&(v&(bi|bj))!=0u;viol=eligible&&(v&(bi|bj))==(bi|bj);}
    if(eligible){if(viol)++*bad;else ++*good;}
}

static int verify_a(const p2_evidence *a)
{
    for(uint16_t i=0;i<a->rule_n;i++){
        uint32_t lo,hi;const p2_key *k=&a->keys[i];
        int enough=a->feature_on[k->i]>=a->cfg.min_support&&a->feature_on[k->j]>=a->cfg.min_support&&
            a->feature_known[k->i]-a->feature_on[k->i]>=a->cfg.min_support&&
            a->feature_known[k->j]-a->feature_on[k->j]>=a->cfg.min_support;
        int state=enough?expected_state(&a->cfg,a->counts[i].good,a->counts[i].bad,a->rule_n,&lo,&hi):P2_UNKNOWN;
        if((int)a->results[i].state!=state)return 0;
        if(state!=P2_UNKNOWN&&(!close(a->results[i].low_q,lo)||!close(a->results[i].high_q,hi)))return 0;
    }
    return 1;
}

static int verify_b(const p2_windowed *b)
{
    p2_count ref[P2_MAX_RULES]={{0}};
    uint16_t known[P2_FEATURES]={0},on[P2_FEATURES]={0};
    for(uint16_t h=0;h<b->used;h++){
        uint16_t at=(uint16_t)((b->head+h)%b->cfg.window);p2_observation o=b->history[at];
        for(uint8_t f=0;f<b->cfg.features;f++)if((o.known>>f)&1u){++known[f];if((o.value>>f)&1u)++on[f];}
        for(uint16_t i=0;i<b->rule_n;i++)add_ref(&b->keys[i],&ref[i].good,&ref[i].bad,o.value,o.known);
    }
    for(uint16_t i=0;i<b->rule_n;i++){
        if(ref[i].good!=b->counts[i].good||ref[i].bad!=b->counts[i].bad)return 0;
        const p2_key *k=&b->keys[i];
        if(known[k->i]!=b->feature_known[k->i]||known[k->j]!=b->feature_known[k->j]||on[k->i]!=b->feature_on[k->i]||on[k->j]!=b->feature_on[k->j])return 0;
        uint32_t lo,hi;int enough=on[k->i]>=b->cfg.min_support&&on[k->j]>=b->cfg.min_support&&
            (uint32_t)(known[k->i]-on[k->i])>=b->cfg.min_support&&(uint32_t)(known[k->j]-on[k->j])>=b->cfg.min_support;
        int state=enough?expected_state(&b->cfg,ref[i].good,ref[i].bad,b->rule_n,&lo,&hi):P2_UNKNOWN;
        if((int)b->results[i].state!=state)return 0;
    }
    return 1;
}

static int verify_c(const p2_beta *c)
{
    for(uint16_t i=0;i<c->rule_n;i++){
        uint64_t good=(uint64_t)c->counts[i].good+1u,bad=(uint64_t)c->counts[i].bad+1u,s=good+bad;
        uint32_t support=(uint32_t)c->counts[i].good+c->counts[i].bad;
        if(support<c->cfg.min_support){if(c->results[i].state!=P2_UNKNOWN)return 0;continue;}
        if(c->results[i].saturated){if(c->results[i].state!=P2_UNKNOWN)return 0;continue;}
        const p2_key *k=&c->keys[i];
        if(c->feature_on[k->i]<c->cfg.min_support||c->feature_on[k->j]<c->cfg.min_support||
           (uint32_t)(c->feature_known[k->i]-c->feature_on[k->i])<c->cfg.min_support||
           (uint32_t)(c->feature_known[k->j]-c->feature_on[k->j])<c->cfg.min_support){if(c->results[i].state!=P2_UNKNOWN)return 0;continue;}
        long double mean=(long double)bad/s;
        long double variance=(long double)good*bad/(s*s*(s+1u));
        long double delta=(long double)c->cfg.family_alpha_ppm/((long double)c->rule_n*P2_Q);
        long double radius=sqrtl(variance*(1-delta)/delta);
        long double low=mean>radius?mean-radius:0;
        long double high=mean+radius<1?mean+radius:1;
        int state=high<=(long double)c->cfg.tolerance_q/P2_Q?P2_ASSOCIATION:
                  (low>(long double)c->cfg.tolerance_q/P2_Q?P2_NO_RELATION:P2_UNKNOWN);
        uint32_t ref_low=(uint32_t)(low*P2_Q),ref_high=(uint32_t)(high*P2_Q);
        if(c->results[i].low_q>ref_low||c->results[i].high_q<ref_high)return 0;
        if(c->results[i].state!=P2_UNKNOWN&&(int)c->results[i].state!=state)return 0;
    }
    return 1;
}

int p2_reference_check(const p2_evidence *a,const p2_windowed *b,const p2_beta *c)
{
    return verify_a(a)&&verify_b(b)&&verify_c(c);
}
