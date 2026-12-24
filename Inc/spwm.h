#ifndef SPWM_H
#define SPWM_H

#include <stdint.h>
#include <stdbool.h>

/* Configure the 40 kHz carrier. PA4 stays GPIO-low until start. */
void spwm_init(void);

/* Force TIM14 output inactive immediately. Safe from ISR (ERR_CURRENT). */
void spwm_emergency_off(void);

/* Start the carrier and its update interrupt at zero amplitude. */
void spwm_start(void);
/* Stop the carrier and rewind the sine index. */
void spwm_stop(void);

/* Amplitude 0..32768 (Q15). Applied on the next TIM14 update. */
void spwm_set_amplitude_q15(uint16_t amp_q15);
/* Current SPWM amplitude, Q15. */
uint16_t spwm_get_amplitude_q15(void);

/* LUT index 0..799, updated in TIM14 IRQ. */
uint16_t spwm_index(void);

/* True while the SPWM carrier is running. */
bool spwm_is_running(void);

/* Called from TIM14_IRQHandler — keep it short. */
void spwm_on_update_isr(void);

#endif
