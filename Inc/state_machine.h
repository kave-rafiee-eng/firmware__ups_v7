#ifndef STATE_MACHINE_H
#define STATE_MACHINE_H

#include <stdint.h>
#include <stdbool.h>

typedef enum {
    ST_INIT = 0,    /* boot settle before the first mode decision */
    ST_LINE,        /* mains present: all power-stage outputs off, POWER_EN on */
    ST_STANDBY,     /* mains lost, 1CF does not allow inverter */
    ST_SOFTSTART,   /* bus coming up, relay still off */
    ST_BACKUP,      /* inverter running, relay on */
    ST_FAULT,       /* outputs safe, maybe waiting to retry */
    ST_LOCKOUT,     /* retries exhausted; stay safe until reset */
    ST_OFF          /* 1CF low or 3-minute timeout: POWER_EN released */
} ups_state_t;

/* Start in ST_INIT with the power stage off. */
void sm_init(void);
/* One millisecond of the UPS state machine. */
void sm_tick_1ms(void);

ups_state_t sm_state(void); /* current operating state */
const char *sm_state_name(ups_state_t s); /* short name for telemetry */

#endif
