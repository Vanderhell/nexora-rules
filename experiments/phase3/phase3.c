#include "phase3.h"

#include <limits.h>
#include <string.h>

#define PP 1000000u
#define Q16 65536u

static uint64_t isqrt64(uint64_t x)
{
    uint64_t r=0u, b=UINT64_C(1)<<62;
    while (b>x) b>>=2;
    while (b) { if (x>=r+b) { x-=r+b; r=(r>>1)+b; } else r>>=1; b>>=2; }
    return r;
}
static int32_t ln_ratio_q16(uint32_t num, uint32_t den)
{
    if (!num || !den) return 0;
    /* Normalize x=num/den to [1,2), then use the atanh series. */
    int32_t exponent=0; uint64_t x=((uint64_t)num<<31)/den;
    while (x < (UINT64_C(1)<<31)) { x <<= 1; --exponent; }
    while (x >= (UINT64_C(2)<<31)) { x >>= 1; ++exponent; }
    uint64_t z=((x-(UINT64_C(1)<<31))<<31)/(x+(UINT64_C(1)<<31));
    uint64_t z2=(z*z)>>31, term=z, sum=term;
    for (uint32_t k=3;k<=31;k+=2) { term=(term*z2)>>31; sum+=term/k; }
    /* ln(x)=2*sum; convert Q31 to Q16. ln(2) Q16=45426. */
    int64_t out=(int64_t)exponent*45426 + (int64_t)((sum+(UINT64_C(1)<<13))>>14);
    return out>INT32_MAX?INT32_MAX:(out<INT32_MIN?INT32_MIN:(int32_t)out);
}
static uint32_t hoeffding_radius_ppm(uint32_t n, uint32_t alpha_ppm)
{
    if (!n || !alpha_ppm) return PP;
    uint32_t l=(uint32_t)ln_ratio_q16(2u*PP,alpha_ppm);
    uint64_t q=(uint64_t)l*PP*PP/(2u*(uint64_t)n*Q16);
    uint64_t root=isqrt64(q);
    if (root*root<q) ++root;
    return root>PP?PP:(uint32_t)root;
}
static int valid_obs(uint8_t value,uint8_t known)
{ return (known&0xfcu)==0u && (value&0xfcu)==0u && (value&(uint8_t)~known)==0u; }
static int adaptive_valid(const p3_adaptive *m)
{
    if(!m||m->cfg.tolerance_ppm>PP||!m->cfg.confidence_ppm||m->cfg.confidence_ppm>=PP||
       !m->cfg.min_support||m->cfg.window<2u||m->cfg.window>65535u)return 0;
    uint64_t cap=(uint64_t)m->cfg.window*257u;
    return m->good_q8<=cap&&m->bad_q8<=cap&&m->antecedent_q8<=cap;
}
static int sequential_config_valid(const p3_seq_config *c)
{
    if(!c||!c->normal_bad_ppm||c->normal_bad_ppm>=PP||c->fault_bad_ppm<=c->normal_bad_ppm||
       c->fault_bad_ppm>=PP||!c->alpha_ppm||c->alpha_ppm>=PP||!c->beta_ppm||c->beta_ppm>=PP||
       !c->episode_antecedents||c->episode_antecedents>1000000u||!c->max_episodes||c->max_episodes>2000u)return 0;
    uint32_t local=(uint32_t)(((uint64_t)c->alpha_ppm*(PP-c->beta_ppm)/PP)/c->max_episodes);
    return local!=0u;
}
static int sequential_valid(const p3_sequential *m)
{
    if(!m||!sequential_config_valid(&m->cfg)||m->episode_count>m->cfg.episode_antecedents||
       m->episodes_done>m->cfg.max_episodes||m->alarms>m->episodes_done||
       m->normal_decisions>m->episodes_done||m->unknown_decisions>m->episodes_done||
       (uint64_t)m->alarms+m->normal_decisions+m->unknown_decisions>m->episodes_done||
       m->last_decision>P3_SEQ_UNKNOWN||m->alarmed>1u||m->saturated>1u||m->exhausted>1u||
       m->score_q16>INT64_MAX-1000000||m->score_q16<INT64_MIN+1000000)return 0;
    uint32_t local=(uint32_t)(((uint64_t)m->cfg.alpha_ppm*(PP-m->cfg.beta_ppm)/PP)/m->cfg.max_episodes);
    int32_t threshold=ln_ratio_q16(PP-m->cfg.beta_ppm,local);
    if(threshold<=0)threshold=1;
    return m->threshold_q16==threshold&&
           m->lower_q16==ln_ratio_q16(m->cfg.beta_ppm,PP-local);
}
static int rare_valid(const p3_rare *m)
{
    return m&&m->cfg.tolerance_ppm<=PP&&m->cfg.family_alpha_ppm>0u&&m->cfg.family_alpha_ppm<PP&&
       m->cfg.min_support>0u&&m->cfg.count_limit>0u&&m->good<=m->cfg.count_limit&&
       m->bad<=m->cfg.count_limit&&m->antecedent<=m->cfg.count_limit&&
       (uint32_t)m->good+(uint32_t)m->bad==m->antecedent&&m->saturated<=1u;
}
static void classify(uint64_t good_q8,uint64_t bad_q8,uint64_t antecedent_q8,
                     uint32_t min_support,uint32_t tolerance,uint32_t alpha,
                     uint32_t effective_n,p3_result *r)
{
    memset(r,0,sizeof(*r));
    uint64_t total=good_q8+bad_q8;
    uint64_t raw=total/256u;
    r->good=(uint16_t)(good_q8/256u>UINT16_MAX?UINT16_MAX:good_q8/256u);
    r->bad=(uint16_t)(bad_q8/256u>UINT16_MAX?UINT16_MAX:bad_q8/256u);
    r->effective_n=(uint16_t)(effective_n>UINT16_MAX?UINT16_MAX:effective_n);
    if (raw<min_support || antecedent_q8/256u<min_support || total==0u) { r->state=P3_UNKNOWN;r->risk_low_ppm=0u;r->risk_high_ppm=PP;return; }
    uint32_t n=effective_n;
    uint32_t mean=(uint32_t)((bad_q8*PP+total/2u)/total);
    uint32_t radius=hoeffding_radius_ppm(n,alpha);
    uint32_t low=mean>radius?mean-radius:0u, high=mean+radius>PP?PP:mean+radius;
    r->risk_low_ppm=low;r->risk_high_ppm=high;
    r->state=high<=tolerance?P3_ASSOCIATION:(low>tolerance?P3_NOT_ASSOCIATED:P3_UNKNOWN);
}
int p3_adaptive_init(p3_adaptive *m,const p3_adaptive_config *c)
{
    if(!m||!c||c->tolerance_ppm>PP||!c->confidence_ppm||c->confidence_ppm>=PP||
       !c->min_support||c->window<2u||c->window>65535u)return 0;
    memset(m,0,sizeof(*m));m->cfg=*c;m->result.state=P3_UNKNOWN;m->result.risk_high_ppm=PP;return 1;
}
int p3_adaptive_observe(p3_adaptive *m,uint8_t value,uint8_t known)
{
    if(!adaptive_valid(m)||!valid_obs(value,known))return 0;
    uint64_t d=m->cfg.window;
    m->good_q8-=(uint32_t)(m->good_q8/d);m->bad_q8-=(uint32_t)(m->bad_q8/d);m->antecedent_q8-=(uint32_t)(m->antecedent_q8/d);
    if((known&3u)==3u&&(value&1u)){
        m->antecedent_q8+=256u;
        if(value&2u)m->good_q8+=256u;else m->bad_q8+=256u;
    }
    uint64_t n=(m->good_q8+m->bad_q8)/256u;
    uint32_t ne=(uint32_t)(n<2u*m->cfg.window-1u?n:2u*m->cfg.window-1u);
    classify(m->good_q8,m->bad_q8,m->antecedent_q8,m->cfg.min_support,
             m->cfg.tolerance_ppm,PP-m->cfg.confidence_ppm,ne,&m->result);
    return 1;
}
int p3_sequential_init(p3_sequential *m,const p3_seq_config *c)
{
    if(!m||!sequential_config_valid(c))return 0;
    memset(m,0,sizeof(*m));m->cfg=*c;
    uint32_t local_alpha=(uint32_t)(((uint64_t)c->alpha_ppm*(PP-c->beta_ppm)/PP)/c->max_episodes);
    m->threshold_q16=ln_ratio_q16(PP-c->beta_ppm,local_alpha);
    m->lower_q16=ln_ratio_q16(c->beta_ppm,PP-local_alpha);
    if(m->threshold_q16<=0)m->threshold_q16=1;
    return 1;
}
int p3_sequential_observe(p3_sequential *m,uint8_t value,uint8_t known)
{
    if(!sequential_valid(m)||m->exhausted||!valid_obs(value,known))return 0;
    m->last_decision=P3_SEQ_CONTINUE;
    if(m->observations<UINT32_MAX)++m->observations;else m->saturated=1u;
    if((known&3u)!=3u||!(value&1u))return 1;
    uint32_t p0=m->cfg.normal_bad_ppm,p1=m->cfg.fault_bad_ppm;
    int64_t delta=(value&2u)?(int64_t)ln_ratio_q16(PP-p1,PP-p0):
                                    (int64_t)ln_ratio_q16(p1,p0);
    m->score_q16+=delta;
    ++m->episode_count;
    if(m->score_q16>=m->threshold_q16){m->alarmed=1u;m->last_decision=P3_SEQ_ALARM;if(m->alarms<UINT32_MAX)++m->alarms;else m->saturated=1u;m->score_q16=0;m->episode_count=0u;++m->episodes_done;}
    else if(m->score_q16<=m->lower_q16){m->last_decision=P3_SEQ_ACCEPT_NORMAL;if(m->normal_decisions<UINT32_MAX)++m->normal_decisions;m->score_q16=0;m->episode_count=0u;++m->episodes_done;}
    else if(m->episode_count>=m->cfg.episode_antecedents){m->last_decision=P3_SEQ_UNKNOWN;if(m->unknown_decisions<UINT32_MAX)++m->unknown_decisions;m->score_q16=0;m->episode_count=0u;++m->episodes_done;}
    if(m->episodes_done>=m->cfg.max_episodes)m->exhausted=1u;
    if(m->exhausted&&m->last_decision==P3_SEQ_CONTINUE)m->last_decision=P3_SEQ_UNKNOWN;
    return 1;
}
int p3_rare_init(p3_rare *m,const p3_rare_config *c)
{
    if(!m||!c||c->tolerance_ppm>PP||!c->family_alpha_ppm||c->family_alpha_ppm>=PP||
       !c->min_support||!c->count_limit)return 0;
    memset(m,0,sizeof(*m));m->cfg=*c;m->result.state=P3_UNKNOWN;m->result.risk_high_ppm=PP;return 1;
}
int p3_rare_observe(p3_rare *m,uint8_t value,uint8_t known)
{
    if(!rare_valid(m)||!valid_obs(value,known))return 0;
    if((known&3u)==3u&&(value&1u)){
        if(m->antecedent<m->cfg.count_limit)++m->antecedent;else m->saturated=1u;
        if(value&2u){if(m->good<m->cfg.count_limit)++m->good;else m->saturated=1u;}
        else {if(m->bad<m->cfg.count_limit)++m->bad;else m->saturated=1u;}
    }
    if(m->saturated){memset(&m->result,0,sizeof(m->result));m->result.state=P3_UNKNOWN;m->result.risk_high_ppm=PP;m->result.saturated=1u;return 1;}
    uint32_t alpha=m->cfg.family_alpha_ppm/84u;if(!alpha)alpha=1u;
    classify((uint64_t)m->good*256u,(uint64_t)m->bad*256u,(uint64_t)m->antecedent*256u,
             m->cfg.min_support,m->cfg.tolerance_ppm,alpha,(uint32_t)m->antecedent,&m->result);
    m->effective_n=m->antecedent;
    return 1;
}
