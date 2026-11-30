#ifndef CE006_PHASE5_H
#define CE006_PHASE5_H
#include <stdint.h>

typedef enum {
    P5_INITIALIZING=0, P5_LEARNING=1, P5_MONITORING=2, P5_SUSPECT=3,
    P5_ALARM=4, P5_RECOVERY=5, P5_INSUFFICIENT_EVIDENCE=6
} p5_state;
typedef enum { P5_REARMED_CUSUM=0, P5_ADAPTIVE_EWMA=1, P5_DUAL_TIMESCALE=2 } p5_kind;
typedef enum { P5_OK=0, P5_INVALID=1, P5_BAD_STATE=2, P5_SATURATED=3 } p5_status;
typedef struct {
    uint32_t training_observations;
    uint32_t adaptation_window;
    uint32_t recovery_observations;
    uint32_t suspect_clear_q;
    uint32_t suspect_q;
    uint32_t alarm_q;
    uint32_t long_window;
    uint32_t adaptive_suspect_margin_ppm;
    uint32_t adaptive_alarm_margin_ppm;
    p5_kind kind;
} p5_config;
typedef struct {
    p5_config cfg;
    p5_state state, resume_state, last_from, last_to;
    uint32_t train_n, train_bad, normal_ppm, ewma_ppm;
    uint32_t recovery_n, consecutive_bad, transitions;
    uint32_t alarms, acknowledgements, recovered_episodes, unknowns;
    uint64_t observations, score_q, long_score_q, model_updates;
    uint8_t saturated;
} p5_monitor;

int p5_init(p5_monitor *m, const p5_config *cfg);
p5_status p5_start(p5_monitor *m);
/* known=0 records an evidence gap and pauses the current lifecycle state. */
p5_status p5_observe(p5_monitor *m, uint8_t bad, uint8_t known);
/* Only ALARM may be acknowledged. Acknowledgement enters RECOVERY. */
p5_status p5_acknowledge(p5_monitor *m);
/* Clears all learned state and returns to INITIALIZING; caller must start again. */
p5_status p5_reset(p5_monitor *m);
int p5_is_valid(const p5_monitor *m);

#endif
