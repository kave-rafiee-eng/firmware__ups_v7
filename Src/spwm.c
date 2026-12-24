#include "spwm.h"
#include "unfolder.h"
#include "config.h"
#include "sine_lut.h"
#include "ll_inc.h"

static volatile uint16_t s_amp_q15; /* SPWM sine amplitude, Q15 */
static volatile uint16_t s_index;   /* sample index in the 800-point 50 Hz cycle */
static volatile bool     s_running; /* TIM14 40 kHz carrier is running */

/* Force PWM_SINE low as GPIO. The IR2104 shutdown pin is tied high. */
static void pin_gpio_low(void)
{
    LL_GPIO_ResetOutputPin(PIN_PWM_SINE_PORT, PIN_PWM_SINE_PIN);
    LL_GPIO_SetPinMode(PIN_PWM_SINE_PORT, PIN_PWM_SINE_PIN, LL_GPIO_MODE_OUTPUT);
}

/* Hand PA4 to TIM14 so it outputs the sine PWM. */
static void pin_af(void)
{
    LL_GPIO_SetPinOutputType(PIN_PWM_SINE_PORT, PIN_PWM_SINE_PIN, LL_GPIO_OUTPUT_PUSHPULL);
    LL_GPIO_SetPinSpeed(PIN_PWM_SINE_PORT, PIN_PWM_SINE_PIN, LL_GPIO_SPEED_FREQ_HIGH);
    LL_GPIO_SetPinPull(PIN_PWM_SINE_PORT, PIN_PWM_SINE_PIN, LL_GPIO_PULL_NO);
    LL_GPIO_SetAFPin_0_7(PIN_PWM_SINE_PORT, PIN_PWM_SINE_PIN, PIN_PWM_SINE_AF);
    LL_GPIO_SetPinMode(PIN_PWM_SINE_PORT, PIN_PWM_SINE_PIN, LL_GPIO_MODE_ALTERNATE);
}

/* Quarter-wave reconstruction. Returns Q15 magnitude 0..32767. */
/* Rebuild one sine sample from the quarter-wave lookup table. */
static uint16_t lut_mag(uint16_t idx) /* idx: sample in the 800-point cycle */
{
    if (idx < 200u) {
        return sine_lut_q15[idx];
    }
    if (idx < 400u) {
        return sine_lut_q15[399u - idx];
    }
    if (idx < 600u) {
        return sine_lut_q15[idx - 400u];
    }
    return sine_lut_q15[799u - idx];
}

/* TIM14 compare value for one sine sample at the current amplitude. */
static uint32_t ccr_from_index(uint16_t idx, uint16_t amp) /* idx: sine sample; amp: amplitude Q15 */
{
    uint32_t mag = lut_mag(idx);                 /* quarter-wave magnitude, Q15 */
    mag = (mag * (uint32_t)amp) >> 15;           /* scaled by amplitude        */
    return (mag * (SPWM_ARR + 1u)) >> 15;        /* 0..ARR+1                   */
}

/* Configure the 40 kHz SPWM carrier. PA4 stays GPIO-low until start. */
void spwm_init(void)
{
    s_amp_q15 = 0;
    s_index   = 0;
    s_running = false;

    LL_APB1_GRP1_EnableClock(LL_APB1_GRP1_PERIPH_TIM14);

    LL_TIM_DisableCounter(TIM14);
    LL_TIM_SetPrescaler(TIM14, 0);
    LL_TIM_SetAutoReload(TIM14, SPWM_ARR);
    LL_TIM_EnableARRPreload(TIM14);
    LL_TIM_OC_SetMode(TIM14, LL_TIM_CHANNEL_CH1, LL_TIM_OCMODE_PWM1);
    LL_TIM_OC_EnablePreload(TIM14, LL_TIM_CHANNEL_CH1);
    LL_TIM_OC_SetPolarity(TIM14, LL_TIM_CHANNEL_CH1, LL_TIM_OCPOLARITY_HIGH);
    LL_TIM_OC_SetCompareCH1(TIM14, 0);
    LL_TIM_CC_EnableChannel(TIM14, LL_TIM_CHANNEL_CH1);
    LL_TIM_GenerateEvent_UPDATE(TIM14);
    LL_TIM_ClearFlag_UPDATE(TIM14);

    NVIC_SetPriority(TIM14_IRQn, IRQ_PRIO_SPWM);
    NVIC_EnableIRQ(TIM14_IRQn);

    pin_gpio_low();
}

/* Cut PWM_SINE immediately. Safe to call from the overcurrent ISR. */
void spwm_emergency_off(void)
{
    /* Fastest safe path: used from the ERR_CURRENT EXTI ISR.
     * The DcToSin IR2104 /SD is tied to +5G, so the only way to cut the
     * half-bridge is to force PWM_SINE low immediately.
     */
    pin_gpio_low(); /* GPIO low first — do not leave the pin in AF Hi-Z. */
    LL_TIM_DisableIT_UPDATE(TIM14);
    LL_TIM_CC_DisableChannel(TIM14, LL_TIM_CHANNEL_CH1);
    LL_TIM_DisableCounter(TIM14);
    LL_TIM_OC_SetCompareCH1(TIM14, 0);
    s_amp_q15 = 0;
    s_running = false;
}

/* Stop the carrier and rewind the sine index to zero. */
void spwm_stop(void)
{
    spwm_emergency_off();
    s_index = 0;
}

/* Start the 40 kHz carrier and its update interrupt at zero amplitude. */
void spwm_start(void)
{
    if (s_running) {
        return;
    }
    __disable_irq();
    s_index   = 0;
    s_amp_q15 = 0;
    LL_TIM_OC_SetCompareCH1(TIM14, 0);
    LL_TIM_OC_SetMode(TIM14, LL_TIM_CHANNEL_CH1, LL_TIM_OCMODE_PWM1);
    LL_TIM_CC_EnableChannel(TIM14, LL_TIM_CHANNEL_CH1);
    LL_TIM_GenerateEvent_UPDATE(TIM14);
    LL_TIM_ClearFlag_UPDATE(TIM14);
    LL_TIM_SetCounter(TIM14, 0);
    pin_af();
    LL_TIM_EnableIT_UPDATE(TIM14);
    LL_TIM_EnableCounter(TIM14);
    s_running = true;
    __enable_irq();
}

/* Set the sine amplitude. The next TIM14 update applies it. */
void spwm_set_amplitude_q15(uint16_t amp_q15) /* amp_q15: requested SPWM amplitude, Q15 */
{
    if (amp_q15 > SPWM_DUTY_MAX_Q15) {
        amp_q15 = (uint16_t)SPWM_DUTY_MAX_Q15;
    }
    s_amp_q15 = amp_q15;
}

/* Current SPWM amplitude, Q15. */
uint16_t spwm_get_amplitude_q15(void)
{
    return s_amp_q15;
}

/* Current sample index in the 800-point 50 Hz cycle. */
uint16_t spwm_index(void)
{
    return s_index;
}

/* True while the SPWM carrier is running. */
bool spwm_is_running(void)
{
    return s_running;
}

/* TIM14 update: advance one sine sample and update the unfolder. */
void spwm_on_update_isr(void)
{
    if (!s_running) {
        return;
    }
    uint16_t idx = s_index + 1u; /* next sample of the 50 Hz sine */
    if (idx >= SPWM_SAMPLES_PER_CYCLE) {
        idx = 0;
    }
    s_index = idx;
    LL_TIM_OC_SetCompareCH1(TIM14, ccr_from_index(idx, s_amp_q15));
    unfolder_update_from_index(idx);
}
