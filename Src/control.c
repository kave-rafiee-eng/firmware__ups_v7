#include "control.h"
#include "config.h"
#include "measure.h"
#include "pwm_pushpull.h"
#include "spwm.h"

static bool     s_frozen;   /* PI held; duty and SPWM amplitude stay idle */
static uint32_t s_vref_mv;  /* ramped DC-bus voltage setpoint, millivolts */
static int32_t  s_integ;    /* PI integrator, stored as duty_q15 * 256 */

/* Hold the voltage loop frozen at a zero setpoint. */
void control_init(void)
{
    s_frozen = true;
    s_vref_mv = 0;
    s_integ = 0;
}

/* Clear the PI and ramp the DC-bus setpoint up from zero. */
void control_reset_and_softstart(void)
{
    s_integ   = 0;
    s_vref_mv = 0;
    s_frozen  = false;
    pwm_pp_set_duty_q15(0);
    spwm_set_amplitude_q15(0);
}

/* Stop the PI and forget its integrator and setpoint. */
void control_freeze(void)
{
    s_frozen  = true;
    s_integ   = 0;
    s_vref_mv = 0;
}

/* Regulate the DC bus and set the SPWM amplitude for this millisecond. */
void control_tick_1ms(bool inverter_running) /* true while SOFTSTART or BACKUP should regulate */
{
    if (!inverter_running || s_frozen) {
        return;
    }

    /* Ramp the Vbus reference during soft-start. */
    if (s_vref_mv < VBUS_REF_MV) {
        s_vref_mv += VBUS_SOFTSTART_MV_PER_MS;
        if (s_vref_mv > VBUS_REF_MV) {
            s_vref_mv = VBUS_REF_MV;
        }
    }

    int32_t err = (int32_t)s_vref_mv - (int32_t)measure_vbus_mv(); /* bus error, mV */

    s_integ += (int32_t)VBUS_KI_Q8 * err;
    if (s_integ > VBUS_INTEGRAL_MAX_Q15) {
        s_integ = VBUS_INTEGRAL_MAX_Q15;
    }
    if (s_integ < 0) {
        s_integ = 0;
    }

    int32_t duty = ((int32_t)VBUS_KP_Q8 * err) / 256 + s_integ / 256; /* push-pull duty command, Q15 */
    if (duty < 0) {
        duty = 0;
    }
    if (duty > (int32_t)PUSHPULL_DUTY_MAX_Q15) {
        duty = (int32_t)PUSHPULL_DUTY_MAX_Q15;
    }
    pwm_pp_set_duty_q15((uint16_t)duty);

    /* SPWM amplitude: feed-forward Vnom/Vmeas, then current foldback. */
    uint32_t vbus = measure_vbus_mv(); /* measured DC bus, millivolts */
    uint16_t amp  = 0;                 /* SPWM amplitude command, Q15 */
    if (vbus >= VBUS_FF_MIN_MV) {
        uint32_t ff_den = vbus; /* feed-forward divider, bus voltage in mV */
        uint32_t amp32 = ((uint32_t)SPWM_DUTY_MAX_Q15 * (uint32_t)(VBUS_FF_NOM_MV / 100u))
                         / (ff_den / 100u); /* amplitude before current foldback, Q15 */
        if (amp32 > SPWM_DUTY_MAX_Q15) {
            amp32 = SPWM_DUTY_MAX_Q15;
        }
        amp = (uint16_t)amp32;
    }

    uint32_t iout = measure_iout_ma(); /* measured output current, milliamps */
    if (iout >= IOUT_MAX_MA) {
        amp = 0;
    } else if (iout > IOUT_FOLDBACK_MA) {
        uint32_t span    = IOUT_MAX_MA - IOUT_FOLDBACK_MA; /* foldback current range, mA */
        uint32_t remain  = IOUT_MAX_MA - iout;            /* headroom left before cutoff, mA */
        amp = (uint16_t)(((uint32_t)amp * remain) / span);
    }

    /* Hold SPWM at 0 until the bus is close to the (ramped) reference
     * and at least halfway to the final setpoint. */
    if ((s_vref_mv > 20000u && vbus + 20000u < s_vref_mv) ||
        (vbus < (VBUS_REF_MV / 2u))) {
        amp = 0;
    }

    spwm_set_amplitude_q15(amp);
}
