#ifndef CONTROL_H
#define CONTROL_H

#include <stdint.h>
#include <stdbool.h>

/* Hold the voltage loop frozen at a zero setpoint. */
void control_init(void);

/* Reset integrators and soft-start the Vbus ramp from 0. */
void control_reset_and_softstart(void);

/* Hold the loops frozen (duty already forced to 0 by the PWM modules). */
void control_freeze(void);

/* 1 ms tick: Vbus PI -> push-pull duty; feed-forward + foldback -> SPWM amp.
 * Only has an effect while the inverter is running.
 */
void control_tick_1ms(bool inverter_running);

#endif
