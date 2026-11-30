#include "phase5.h"
#include <limits.h>
#include <string.h>

#define P5_PPM UINT32_C(1000000)
static int config_valid(const p5_config*c)
{
    return c&&c->training_observations>=8u&&c->training_observations<=1000000u&&
      c->adaptation_window>=2u&&c->adaptation_window<=1000000u&&
      c->recovery_observations>0u&&c->recovery_observations<=1000000u&&
      c->suspect_clear_q<c->suspect_q&&c->suspect_q<c->alarm_q&&c->alarm_q>0u&&
      c->long_window>=2u&&c->long_window<=1000000u&&
      c->adaptive_suspect_margin_ppm>0u&&
      c->adaptive_suspect_margin_ppm<c->adaptive_alarm_margin_ppm&&
      c->adaptive_alarm_margin_ppm<P5_PPM&&c->kind<=P5_DUAL_TIMESCALE;
}
static void sat_inc32(uint32_t*x,uint8_t*sat){if(*x<UINT32_MAX)++*x;else *sat=1u;}
static void sat_inc64(uint64_t*x,uint8_t*sat){if(*x<UINT64_MAX)++*x;else *sat=1u;}
static void transition(p5_monitor*m,p5_state s)
{
    if(m->state!=s){m->last_from=m->state;m->last_to=s;m->state=s;sat_inc32(&m->transitions,&m->saturated);}
}
int p5_is_valid(const p5_monitor*m)
{
    if(!m||!config_valid(&m->cfg)||m->state>P5_INSUFFICIENT_EVIDENCE||
       m->resume_state>P5_RECOVERY||m->last_from>P5_INSUFFICIENT_EVIDENCE||
       m->last_to>P5_INSUFFICIENT_EVIDENCE||m->train_n>m->cfg.training_observations||
       m->train_bad>m->train_n||m->normal_ppm>P5_PPM||m->ewma_ppm>P5_PPM||
       m->recovery_n>m->cfg.recovery_observations||m->score_q>m->cfg.alarm_q||
       m->long_score_q>P5_PPM||m->saturated>1u)return 0;
    if(m->state==P5_INSUFFICIENT_EVIDENCE&&m->resume_state==P5_INSUFFICIENT_EVIDENCE)return 0;
    return 1;
}
static void initialize(p5_monitor*m,const p5_config*c)
{
    memset(m,0,sizeof(*m));m->cfg=*c;m->state=P5_INITIALIZING;
    m->last_from=P5_INITIALIZING;m->last_to=P5_INITIALIZING;
}
int p5_init(p5_monitor*m,const p5_config*c)
{
    if(!m||!config_valid(c))return 0;
    initialize(m,c);return 1;
}
p5_status p5_start(p5_monitor*m)
{
    if(!p5_is_valid(m))return P5_INVALID;
    if(m->state!=P5_INITIALIZING)return P5_BAD_STATE;
    transition(m,P5_LEARNING);return P5_OK;
}
static uint32_t ewma_step(uint32_t old,uint32_t sample,uint32_t window)
{
    int64_t delta=(int64_t)sample-(int64_t)old;
    if(delta==0)return old;
    int64_t step=delta/(int64_t)window;
    if(step==0)step=delta>0?1:-1;
    int64_t out=(int64_t)old+step;
    return out<0?0u:(out>(int64_t)P5_PPM?P5_PPM:(uint32_t)out);
}
static void alarm_now(p5_monitor*m)
{
    transition(m,P5_ALARM);sat_inc32(&m->alarms,&m->saturated);
    m->score_q=m->cfg.alarm_q;
}
static void observe_monitoring(p5_monitor*m,uint8_t bad)
{
    uint32_t sample=bad?P5_PPM:0u;
    if(m->cfg.kind==P5_ADAPTIVE_EWMA){
        m->ewma_ppm=ewma_step(m->ewma_ppm,sample,m->cfg.adaptation_window);
        uint32_t alarm_at=m->normal_ppm+m->cfg.adaptive_alarm_margin_ppm;
        uint32_t suspect_at=m->normal_ppm+m->cfg.adaptive_suspect_margin_ppm;
        if(alarm_at>P5_PPM)alarm_at=P5_PPM;
        if(suspect_at>P5_PPM)suspect_at=P5_PPM;
        if(m->ewma_ppm>=alarm_at){alarm_now(m);return;}
        if(m->ewma_ppm>=suspect_at){transition(m,P5_SUSPECT);return;}
        /* Adaptation is allowed only after the observation is still classified as normal. */
        uint32_t previous=m->normal_ppm;
        /* Keep the reference model materially slower than the detector.  The
           fast EWMA is evidence; the slow EWMA is a guarded normal estimate. */
        m->normal_ppm=ewma_step(m->normal_ppm,sample,m->cfg.adaptation_window*16u);
        if(m->normal_ppm!=previous)sat_inc64(&m->model_updates,&m->saturated);
        return;
    }
    int64_t residual=bad?(int64_t)(P5_PPM-m->normal_ppm):-(int64_t)m->normal_ppm;
    if(m->cfg.kind==P5_REARMED_CUSUM){
        if(residual>0){uint64_t d=(uint64_t)residual,remaining=(uint64_t)m->cfg.alarm_q-m->score_q;m->score_q=d>=remaining?m->cfg.alarm_q:m->score_q+d;}
        else if(residual<0){uint64_t magnitude=(uint64_t)(-residual);m->score_q=magnitude>=m->score_q?0u:m->score_q-magnitude;}
        else m->score_q+=(uint64_t)residual;
    }else{
        if(residual>0){uint64_t d=(uint64_t)residual,remaining=(uint64_t)m->cfg.alarm_q-m->score_q;m->score_q=d>=remaining?m->cfg.alarm_q:m->score_q+d;}
        else if(residual<0){uint64_t magnitude=(uint64_t)(-residual);m->score_q=magnitude>=m->score_q?0u:m->score_q-magnitude;}
        else m->score_q+=(uint64_t)residual;
        m->long_score_q=ewma_step((uint32_t)m->long_score_q,sample,m->cfg.long_window);
    }
    uint32_t long_excess=(uint32_t)m->long_score_q>m->normal_ppm?
      (uint32_t)m->long_score_q-m->normal_ppm:0u;
    if(m->score_q>=m->cfg.alarm_q||
       (m->cfg.kind==P5_DUAL_TIMESCALE&&long_excess>=m->cfg.adaptive_alarm_margin_ppm)){
        alarm_now(m);return;
    }
    if(m->score_q>=m->cfg.suspect_q||
       (m->cfg.kind==P5_DUAL_TIMESCALE&&long_excess>=m->cfg.adaptive_suspect_margin_ppm))
        transition(m,P5_SUSPECT);
}
p5_status p5_observe(p5_monitor*m,uint8_t bad,uint8_t known)
{
    if(!p5_is_valid(m)||bad>1u||known>1u||(bad&&!known))return P5_INVALID;
    if(m->state==P5_INITIALIZING)return P5_BAD_STATE;
    sat_inc64(&m->observations,&m->saturated);
    if(!known){if(m->state!=P5_INSUFFICIENT_EVIDENCE){m->resume_state=m->state;transition(m,P5_INSUFFICIENT_EVIDENCE);}sat_inc32(&m->unknowns,&m->saturated);return P5_OK;}
    if(m->state==P5_INSUFFICIENT_EVIDENCE)transition(m,m->resume_state);
    if(m->state==P5_LEARNING){
        sat_inc32(&m->train_n,&m->saturated);if(bad)sat_inc32(&m->train_bad,&m->saturated);
        if(m->train_n>=m->cfg.training_observations){
            m->normal_ppm=(uint32_t)(((uint64_t)m->train_bad*P5_PPM+m->train_n/2u)/m->train_n);
            m->ewma_ppm=m->normal_ppm;m->long_score_q=m->normal_ppm;
            transition(m,P5_MONITORING);
        }
        return P5_OK;
    }
    if(m->state==P5_ALARM||m->state==P5_INITIALIZING)return P5_OK;
    if(m->state==P5_RECOVERY){
        if(bad)m->recovery_n=0u;else sat_inc32(&m->recovery_n,&m->saturated);
        if(m->cfg.kind==P5_DUAL_TIMESCALE)
            m->long_score_q=ewma_step((uint32_t)m->long_score_q,bad?P5_PPM:0u,m->cfg.long_window);
        if(m->recovery_n>=m->cfg.recovery_observations){
            m->score_q=0u;m->recovery_n=0u;sat_inc32(&m->recovered_episodes,&m->saturated);
            transition(m,P5_MONITORING);
        }
        return P5_OK;
    }
    if(m->state==P5_MONITORING){observe_monitoring(m,bad);return P5_OK;}
    if(m->state==P5_SUSPECT){
        uint32_t sample=bad?P5_PPM:0u;
        if(m->cfg.kind==P5_ADAPTIVE_EWMA){
            m->ewma_ppm=ewma_step(m->ewma_ppm,sample,m->cfg.adaptation_window);
            uint32_t alarm_at=m->normal_ppm+m->cfg.adaptive_alarm_margin_ppm;
            if(alarm_at>P5_PPM)alarm_at=P5_PPM;
            if(m->ewma_ppm>=alarm_at){alarm_now(m);return P5_OK;}
            uint32_t clear_at=m->normal_ppm+m->cfg.adaptive_suspect_margin_ppm/2u;
            if(m->ewma_ppm<=clear_at)transition(m,P5_MONITORING);
        }else{
            int64_t residual=bad?(int64_t)(P5_PPM-m->normal_ppm):-(int64_t)m->normal_ppm;
            if(residual>0){uint64_t d=(uint64_t)residual,remaining=(uint64_t)m->cfg.alarm_q-m->score_q;m->score_q=d>=remaining?m->cfg.alarm_q:m->score_q+d;}
            else if(residual<0){uint64_t d=(uint64_t)(-residual);m->score_q=d>=m->score_q?0u:m->score_q-d;}
            if(m->cfg.kind==P5_DUAL_TIMESCALE)m->long_score_q=ewma_step((uint32_t)m->long_score_q,sample,m->cfg.long_window);
            uint32_t lx=(uint32_t)m->long_score_q>m->normal_ppm?(uint32_t)m->long_score_q-m->normal_ppm:0u;
            if(m->score_q>=m->cfg.alarm_q||(m->cfg.kind==P5_DUAL_TIMESCALE&&lx>=m->cfg.adaptive_alarm_margin_ppm)){alarm_now(m);return P5_OK;}
            if(m->score_q<=m->cfg.suspect_clear_q&&
               (m->cfg.kind!=P5_DUAL_TIMESCALE||lx<=m->cfg.adaptive_suspect_margin_ppm/2u))transition(m,P5_MONITORING);
        }
    }
    return P5_OK;
}
p5_status p5_acknowledge(p5_monitor*m)
{
    if(!p5_is_valid(m))return P5_INVALID;
    if(m->state!=P5_ALARM)return P5_BAD_STATE;
    m->score_q=0u;m->recovery_n=0u;sat_inc32(&m->acknowledgements,&m->saturated);
    transition(m,P5_RECOVERY);return P5_OK;
}
p5_status p5_reset(p5_monitor*m)
{
    if(!m||!config_valid(&m->cfg))return P5_INVALID;
    p5_config c=m->cfg;initialize(m,&c);return P5_OK;
}
