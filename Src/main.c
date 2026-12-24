/**
 * Offline UPS firmware — STM32F030K6T6, CMSIS + LL, no HAL, no RTOS.
 *
 * See Inc/config.h for the pin map, polarities and every tunable.
 * See README.md for the first power-up procedure.
 */
#include "config.h"
#include "ll_inc.h"
#include "bsp.h"
#include "io.h"
#include "pwm_pushpull.h"
#include "spwm.h"
#include "unfolder.h"
#include "adc_dma.h"
#include "measure.h"
#include "control.h"
#include "protect.h"
#include "line.h"
#include "state_machine.h"
#include "uart_tx.h"

/* Start every firmware module. PWM pins stay GPIO-low until a later start call. */
static void modules_init(void)
{
    io_init();
    uart_init();
    pwm_pp_init();
    spwm_init();
    unfolder_init();
    adc_dma_init();
    measure_init();
    control_init();
    protect_init();
    line_init();
    sm_init();
    adc_dma_start();
}

/* Boot order, then the 1 ms loop, or the open-loop PWM bench mode. */
int main(void)
{
    /* Safe GPIO states first, while still on HSI, so PWM/relay pins are not
     * left floating during PLL lock (DS reset state is analog/Hi-Z). */
    bsp_gpio_init();
    bsp_clock_init();
    bsp_systick_init();
    modules_init();
    bsp_iwdg_init();

    uint32_t last_ms = bsp_millis(); /* last 1 ms tick already handled */

#define TEST_PWM_ONLY 0
#if TEST_PWM_ONLY
    /* Bench mode: push-pull + SPWM + unfolder, fixed duty/amplitude.
     * Relay stays off (sm_init already forced it safe). No state machine. */
    uart_write("TEST_PWM PA7/PA8 + PA4 + HB duty=");
    uart_write_u32(TEST_PWM_DUTY_Q15);
    uart_write(" amp=");
    uart_write_u32(TEST_SPWM_AMP_Q15);
    uart_write_crlf();
    pwm_pp_start();
    pwm_pp_set_duty_q15(TEST_PWM_DUTY_Q15);
    unfolder_start();
    spwm_start();
    spwm_set_amplitude_q15(TEST_SPWM_AMP_Q15);

    for (;;) {
        uint32_t now = bsp_millis(); /* current millisecond count from SysTick */
        if (now != last_ms) {
            last_ms++;
            measure_tick_1ms();
            uart_telemetry_tick_1ms();
            bsp_iwdg_kick();
        } else {
            __WFI();
        }
    }
#else
    for (;;) {
        uint32_t now = bsp_millis(); /* current millisecond count from SysTick */
        if (now != last_ms) {
            /* Catch up if a tick was missed (should not happen). */
            last_ms++;
            measure_tick_1ms();
            line_tick_1ms();
            sm_tick_1ms();
            uart_telemetry_tick_1ms();
            bsp_iwdg_kick();
        } else {
            __WFI();
        }
    }
#endif
}
