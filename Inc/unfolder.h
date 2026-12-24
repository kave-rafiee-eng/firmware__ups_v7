#ifndef UNFOLDER_H
#define UNFOLDER_H

#include <stdint.h>
#include <stdbool.h>

/* Both H-bridge legs off until unfolder_start(). */
void unfolder_init(void);

/* Both legs off immediately. Safe from ISR. */
void unfolder_emergency_off(void);

/* Allow the TIM14 ISR to drive the H-bridge. */
void unfolder_start(void);
/* Stop the 50 Hz unfolder. */
void unfolder_stop(void);

/* Drive the H-bridge from the current SPWM LUT index.
 * Called from the TIM14 ISR after the compare value is loaded.
 */
void unfolder_update_from_index(uint16_t lut_index);

/* True while the unfolder follows the sine index. */
bool unfolder_is_running(void);

#endif
