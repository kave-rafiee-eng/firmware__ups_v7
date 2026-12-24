#ifndef PWM_PUSHPULL_H
#define PWM_PUSHPULL_H

#include <stdint.h>
#include <stdbool.h>

/* Configure TIM1 and TIM3. Pins stay GPIO-low until start. */
void pwm_pp_init(void);

/* Force both channels inactive (safe). May be called from ISR. */
void pwm_pp_emergency_off(void);

/* Enable / disable the timers and pins. duty starts at 0. */
void pwm_pp_start(void);
void pwm_pp_stop(void);

/* Set instantaneous duty, Q15 (0..32768 == 0..1). Clamped to DUTY_MAX. */
void pwm_pp_set_duty_q15(uint16_t duty_q15);
/* Last commanded push-pull duty, Q15. */
uint16_t pwm_pp_get_duty_q15(void);

/* True while the 25 kHz pair is running. */
bool pwm_pp_is_running(void);

#endif
