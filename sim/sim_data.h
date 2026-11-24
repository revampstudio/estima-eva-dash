/* sim_data.h - made-up car data for the simulator, the screenshot exporter and the unit tests.
 * Plain C, no SDL and no LVGL: it only fills a car_data_t and runs the warning state machine. */
#ifndef SIM_DATA_H
#define SIM_DATA_H

#include "../firmware/logic/warn.h"

#define SIM_TICK_MS 100u

typedef struct {
    warn_ctx_t warn;
    car_data_t car;
    warn_out_t out;
    bool link_alive;        /* true: every tick counts as a fresh reply from the adapter */
    bool o2_switching;      /* true: the O2 voltage flips rich/lean like a healthy sensor */
    uint32_t sound_once;    /* one-shot sounds seen since the caller last cleared this */
    uint32_t poll_next;     /* demo drive: the next OBD poll slot to deliver */
} sim_t;

void sim_power_on(sim_t *s);                    /* cold boot: clock 0, no link, no data            */
void sim_healthy(sim_t *s);                     /* link up, every value valid, warm cruise values  */
void sim_tick(sim_t *s, uint32_t ms);           /* advance the clock by ms and run the state machine once */
void sim_run(sim_t *s, uint32_t ms);            /* the same in SIM_TICK_MS steps                   */
void sim_run_until(sim_t *s, uint32_t now_ms);

/* Gallery: drive the machine, through its real thresholds and hold times, to the picture
 * that represents state `st` (for the twelve v2 screens: the mock-up's own numbers). */
void sim_gallery(sim_t *s, warn_state_t st);

/* Scenarios */
typedef enum {
    SCN_COLD_START = 0, SCN_NORMAL_DRIVE, SCN_OVERHEAT, SCN_ALTERNATOR, SCN_LINK_LOSS, SCN_MULTI_FAULT, SCN_DEMO, SCN_COUNT
} scenario_t;
const char *scenario_name(scenario_t sc);
uint32_t scenario_length_ms(scenario_t sc);
/* Set the car data for scenario time t (ms since its power-on). Call before sim_tick(). */
void scenario_apply(scenario_t sc, uint32_t t_ms, sim_t *s);
/* The order in which each scenario is expected to own the screen (ends with WARN_STATE_COUNT). */
const warn_state_t *scenario_expected(scenario_t sc);

#endif
