#include "unfolder.h"
#include "config.h"
#include "ll_inc.h"

static volatile bool s_running; /* 50 Hz H-bridge follows the SPWM sample index */

/* Drive both unfolder legs low so neither half of the H-bridge is on. */
static void both_off(void)
{
    LL_GPIO_ResetOutputPin(PIN_HB_A_PORT, PIN_HB_A_PIN);
    LL_GPIO_ResetOutputPin(PIN_HB_B_PORT, PIN_HB_B_PIN);
}

/* Both H-bridge legs off. They stay off until unfolder_start(). */
void unfolder_init(void)
{
    s_running = false;
    both_off();
    LL_GPIO_SetPinMode(PIN_HB_A_PORT, PIN_HB_A_PIN, LL_GPIO_MODE_OUTPUT);
    LL_GPIO_SetPinMode(PIN_HB_B_PORT, PIN_HB_B_PIN, LL_GPIO_MODE_OUTPUT);
}

/* Both legs off immediately. Safe to call from the overcurrent ISR. */
void unfolder_emergency_off(void)
{
    both_off();
    s_running = false;
}

/* Stop the 50 Hz unfolder. Same path as the emergency cut. */
void unfolder_stop(void)
{
    unfolder_emergency_off();
}

/* Allow the TIM14 ISR to drive the H-bridge. Both legs start off. */
void unfolder_start(void)
{
    both_off();
    s_running = true;
}

/* True while the unfolder is following the sine index. */
bool unfolder_is_running(void)
{
    return s_running;
}

/* Pick the H-bridge leg for this sine sample, with a both-off gap at each zero. */
void unfolder_update_from_index(uint16_t lut_index) /* lut_index: current 0..799 sine sample */
{
    if (!s_running) {
        both_off();
        return;
    }

    const uint16_t half = UNFOLDER_DEADTIME_SAMPLES / 2u; /* samples of both-off on each side of a zero */
    const uint16_t z0_lo = (uint16_t)(SPWM_SAMPLES_PER_CYCLE - half); /* start of the dead zone at index 0 */
    const uint16_t z1_lo = (uint16_t)(400u - half); /* start of the dead zone at the mid-cycle zero */
    const uint16_t z1_hi = (uint16_t)(400u + half); /* end of the mid-cycle both-off window */

    /* Both-off windows around the two zero crossings (index 0 and 400). */
    if (lut_index < half || lut_index >= z0_lo ||
        (lut_index >= z1_lo && lut_index < z1_hi)) {
        both_off();
        return;
    }

    const bool positive = (lut_index < 400u); /* true on the first half-cycle of the sine */
#if UNFOLDER_A_IS_POSITIVE
    const bool a_on = positive;  /* drive H-BRIDGE-A on the positive half-cycle */
#else
    const bool a_on = !positive; /* drive H-BRIDGE-A on the negative half-cycle */
#endif
    if (a_on) {
        LL_GPIO_ResetOutputPin(PIN_HB_B_PORT, PIN_HB_B_PIN);
        LL_GPIO_SetOutputPin(PIN_HB_A_PORT, PIN_HB_A_PIN);
    } else {
        LL_GPIO_ResetOutputPin(PIN_HB_A_PORT, PIN_HB_A_PIN);
        LL_GPIO_SetOutputPin(PIN_HB_B_PORT, PIN_HB_B_PIN);
    }
}
