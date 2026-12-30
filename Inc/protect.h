#ifndef PROTECT_H
#define PROTECT_H

#include <stdint.h>
#include <stdbool.h>

typedef enum {
    FAULT_NONE = 0,        /* no active fault */
    FAULT_OVERCURRENT,     /* ERR_CURRENT latch, or firmware Iout limit */
    FAULT_VBUS_OV,         /* DC bus above VBUS_OV_MV */
    FAULT_VBUS_UV,         /* DC bus collapsed after it had come up */
    FAULT_VBAT_UV,         /* battery below VBAT_UV_MV */
    FAULT_VBAT_OV,         /* battery above VBAT_OV_MV */
    FAULT_OVERTEMP,        /* NTC ADC at or below NTC_TRIP_ADC */
    FAULT_LOCKOUT          /* too many retries in the window */
} fault_id_t;

/* Clear fault state and arm the ERR_CURRENT interrupt. */
void protect_init(void);

/* Fast path: called from EXTI ISR on ERR_CURRENT rising. Kills PWM immediately. */
void protect_on_err_current_isr(void);

/* Polled at 1 ms. Returns true if a new fault was declared this tick. */
bool protect_tick_1ms(bool inverter_should_run);

fault_id_t protect_fault(void);            /* active fault id */
fault_id_t protect_fault_cause(void);      /* last real fault; kept across lockout */
bool       protect_is_latched(void);       /* lockout: needs mains return or a reset */
bool       protect_is_pending_retry(void); /* waiting out the retry delay */
uint8_t    protect_retry_count(void);      /* faults inside the current window */

/* After the latch is cleared and conditions are healthy, allow a retry.
 * Returns true when the caller may re-enter soft-start.
 */
bool protect_try_clear_for_retry(void);

/* Pulse RESET_C_ERR to clear the 74HC74. */
void protect_pulse_reset_latch(void);

const char *protect_fault_name(fault_id_t id); /* short name for the telemetry line */

/* Forget retries when mains returns (LINE). */
void protect_clear_on_line(void);

/* Battery, NTC, latch and lockout allow a soft-start. */
bool protect_inputs_ok_for_start(void);

#endif
