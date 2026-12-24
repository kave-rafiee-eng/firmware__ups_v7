#include "pwm_pushpull.h"
#include "config.h"
#include "ll_inc.h"

static volatile uint16_t s_duty_q15; /* commanded push-pull duty, Q15 (32768 = 100%) */
static volatile bool     s_running;  /* TIM1 and TIM3 are generating the 25 kHz pair */

/* Force PWM_A and PWM_B low as GPIO, off the timer alternate function. */
static void pins_gpio_low(void)
{
    LL_GPIO_ResetOutputPin(PIN_PWM_A_PORT, PIN_PWM_A_PIN);
    LL_GPIO_SetPinMode(PIN_PWM_A_PORT, PIN_PWM_A_PIN, LL_GPIO_MODE_OUTPUT);
    LL_GPIO_ResetOutputPin(PIN_PWM_B_PORT, PIN_PWM_B_PIN);
    LL_GPIO_SetPinMode(PIN_PWM_B_PORT, PIN_PWM_B_PIN, LL_GPIO_MODE_OUTPUT);
}

/* Hand PA7 and PA8 to TIM3 and TIM1 so they output PWM. */
static void pins_af(void)
{
    LL_GPIO_SetPinOutputType(PIN_PWM_A_PORT, PIN_PWM_A_PIN, LL_GPIO_OUTPUT_PUSHPULL);
    LL_GPIO_SetPinSpeed(PIN_PWM_A_PORT, PIN_PWM_A_PIN, LL_GPIO_SPEED_FREQ_HIGH);
    LL_GPIO_SetPinPull(PIN_PWM_A_PORT, PIN_PWM_A_PIN, LL_GPIO_PULL_NO);
    LL_GPIO_SetAFPin_0_7(PIN_PWM_A_PORT, PIN_PWM_A_PIN, PIN_PWM_A_AF);
    LL_GPIO_SetPinMode(PIN_PWM_A_PORT, PIN_PWM_A_PIN, LL_GPIO_MODE_ALTERNATE);

    LL_GPIO_SetPinOutputType(PIN_PWM_B_PORT, PIN_PWM_B_PIN, LL_GPIO_OUTPUT_PUSHPULL);
    LL_GPIO_SetPinSpeed(PIN_PWM_B_PORT, PIN_PWM_B_PIN, LL_GPIO_SPEED_FREQ_HIGH);
    LL_GPIO_SetPinPull(PIN_PWM_B_PORT, PIN_PWM_B_PIN, LL_GPIO_PULL_NO);
    LL_GPIO_SetAFPin_8_15(PIN_PWM_B_PORT, PIN_PWM_B_PIN, PIN_PWM_B_AF);
    LL_GPIO_SetPinMode(PIN_PWM_B_PORT, PIN_PWM_B_PIN, LL_GPIO_MODE_ALTERNATE);
}

/* Write the same compare value to both push-pull phases, capped at 0.47. */
static void apply_ccr(uint16_t duty_q15) /* duty_q15: requested duty before the 0.47 cap */
{
    if (duty_q15 > PUSHPULL_DUTY_MAX_Q15) {
        duty_q15 = (uint16_t)PUSHPULL_DUTY_MAX_Q15;
    }
    s_duty_q15 = duty_q15;
    /* CCR = duty * (ARR+1) / 32768.  0.47 * 1920 ≈ 901  =>  1.21 us dead-time. */
    uint32_t ccr = ((uint32_t)duty_q15 * (PUSHPULL_ARR + 1u)) >> 15; /* compare value loaded into both phases */
    LL_TIM_OC_SetCompareCH1(TIM1, ccr);
    LL_TIM_OC_SetCompareCH2(TIM3, ccr);
}

/* Configure TIM1 (PWM_B) and TIM3 (PWM_A). Pins stay GPIO-low until start. */
void pwm_pp_init(void)
{
    s_duty_q15 = 0;
    s_running  = false;

    LL_APB1_GRP2_EnableClock(LL_APB1_GRP2_PERIPH_TIM1);
    LL_APB1_GRP1_EnableClock(LL_APB1_GRP1_PERIPH_TIM3);

    /* TIM1 master (PWM_B, PA8): edge-aligned 25 kHz, PWM mode 1, TRGO = Enable. */
    LL_TIM_DisableCounter(TIM1);
    LL_TIM_SetPrescaler(TIM1, 0);
    LL_TIM_SetAutoReload(TIM1, PUSHPULL_ARR);
    LL_TIM_SetCounterMode(TIM1, LL_TIM_COUNTERMODE_UP);
    LL_TIM_EnableARRPreload(TIM1);
    LL_TIM_OC_SetMode(TIM1, LL_TIM_CHANNEL_CH1, LL_TIM_OCMODE_PWM1);
    LL_TIM_OC_EnablePreload(TIM1, LL_TIM_CHANNEL_CH1);
#if PWM_B_OUTPUT_POLARITY_INVERT
    LL_TIM_OC_SetPolarity(TIM1, LL_TIM_CHANNEL_CH1, LL_TIM_OCPOLARITY_LOW);
#else
    LL_TIM_OC_SetPolarity(TIM1, LL_TIM_CHANNEL_CH1, LL_TIM_OCPOLARITY_HIGH);
#endif
    LL_TIM_OC_SetCompareCH1(TIM1, 0);
    LL_TIM_CC_EnableChannel(TIM1, LL_TIM_CHANNEL_CH1);
    LL_TIM_SetTriggerOutput(TIM1, LL_TIM_TRGO_ENABLE);
    LL_TIM_EnableAllOutputs(TIM1); /* TIM1 is an advanced timer: MOE must be set. */

    /* TIM3 slave (PWM_A, PA7 / CH2 AF1): same PWM, trigger-mode on ITR0 = TIM1. */
    LL_TIM_DisableCounter(TIM3);
    LL_TIM_SetPrescaler(TIM3, 0);
    LL_TIM_SetAutoReload(TIM3, PUSHPULL_ARR);
    LL_TIM_SetCounterMode(TIM3, LL_TIM_COUNTERMODE_UP);
    LL_TIM_EnableARRPreload(TIM3);
    LL_TIM_OC_SetMode(TIM3, LL_TIM_CHANNEL_CH2, LL_TIM_OCMODE_PWM1);
    LL_TIM_OC_EnablePreload(TIM3, LL_TIM_CHANNEL_CH2);
#if PWM_A_OUTPUT_POLARITY_INVERT
    LL_TIM_OC_SetPolarity(TIM3, LL_TIM_CHANNEL_CH2, LL_TIM_OCPOLARITY_LOW);
#else
    LL_TIM_OC_SetPolarity(TIM3, LL_TIM_CHANNEL_CH2, LL_TIM_OCPOLARITY_HIGH);
#endif
    LL_TIM_OC_SetCompareCH2(TIM3, 0);
    LL_TIM_CC_EnableChannel(TIM3, LL_TIM_CHANNEL_CH2);
    LL_TIM_SetTriggerInput(TIM3, LL_TIM_TS_ITR0);
    LL_TIM_SetSlaveMode(TIM3, LL_TIM_SLAVEMODE_TRIGGER);

    pins_gpio_low();
}

/* Stop both phases immediately. Safe to call from the overcurrent ISR. */
void pwm_pp_emergency_off(void)
{
    /* Safe from ISR. Switch pins to GPIO low FIRST: clearing MOE while the
     * pins are still in AF leaves them Hi-Z (OSSI=0), which can momentarily
     * turn a half-bridge on if the gate pull-down is slow. */
    pins_gpio_low();
    LL_TIM_DisableAllOutputs(TIM1);
    LL_TIM_CC_DisableChannel(TIM1, LL_TIM_CHANNEL_CH1);
    LL_TIM_CC_DisableChannel(TIM3, LL_TIM_CHANNEL_CH2);
    LL_TIM_DisableCounter(TIM1);
    LL_TIM_DisableCounter(TIM3);
    /* Drop out of trigger-mode so a later start can re-arm the slave cleanly. */
    LL_TIM_SetSlaveMode(TIM3, LL_TIM_SLAVEMODE_DISABLED);
    s_duty_q15 = 0;
    LL_TIM_OC_SetCompareCH1(TIM1, 0);
    LL_TIM_OC_SetCompareCH2(TIM3, 0);
    s_running = false;
}

/* Stop the push-pull pair. Same path as the emergency cut. */
void pwm_pp_stop(void)
{
    pwm_pp_emergency_off();
}

/* Start the 25 kHz pair, 180 degrees apart, at zero duty. */
void pwm_pp_start(void)
{
    if (s_running) {
        return;
    }

    /* Whole start is a critical section so an EXTI kill cannot race with CEN. */
    __disable_irq();

    apply_ccr(0);

    LL_TIM_SetSlaveMode(TIM3, LL_TIM_SLAVEMODE_TRIGGER);
    LL_TIM_SetTriggerInput(TIM3, LL_TIM_TS_ITR0);
    LL_TIM_OC_SetMode(TIM1, LL_TIM_CHANNEL_CH1, LL_TIM_OCMODE_PWM1);
    LL_TIM_OC_SetMode(TIM3, LL_TIM_CHANNEL_CH2, LL_TIM_OCMODE_PWM1);
    LL_TIM_CC_EnableChannel(TIM1, LL_TIM_CHANNEL_CH1);
    LL_TIM_CC_EnableChannel(TIM3, LL_TIM_CHANNEL_CH2);
    LL_TIM_EnableAllOutputs(TIM1);

    /* Latch ARR/CCR into the shadow registers, then set the 180 deg phase.
     * UG also clears CNT, so the phase write MUST come after the update event. */
    LL_TIM_GenerateEvent_UPDATE(TIM1);
    LL_TIM_GenerateEvent_UPDATE(TIM3);
    LL_TIM_ClearFlag_UPDATE(TIM1);
    LL_TIM_ClearFlag_UPDATE(TIM3);
    LL_TIM_SetCounter(TIM1, 0);
    LL_TIM_SetCounter(TIM3, (PUSHPULL_ARR + 1u) / 2u);

    /* CCR=0 => PWM mode 1 never asserts, so AF can be applied before CEN. */
    pins_af();

    /* Enabling TIM1 generates TRGO=Enable (MMS), which starts TIM3 (ITR0=TIM1). */
    LL_TIM_EnableCounter(TIM1);
    s_running = true;
    __enable_irq();
}

/* Update the push-pull duty while the timers are running. */
void pwm_pp_set_duty_q15(uint16_t duty_q15) /* duty_q15: new push-pull duty, Q15 */
{
    if (!s_running) {
        return;
    }
    apply_ccr(duty_q15);
}

/* Last commanded push-pull duty, Q15. */
uint16_t pwm_pp_get_duty_q15(void)
{
    return s_duty_q15;
}

/* True while TIM1 and TIM3 are generating the push-pull pair. */
bool pwm_pp_is_running(void)
{
    return s_running;
}
