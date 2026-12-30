#include "bsp.h"
#include "config.h"
#include "ll_inc.h"

static volatile uint32_t s_millis; /* milliseconds since boot, bumped by SysTick */

/* Milliseconds since boot. */
uint32_t bsp_millis(void)
{
    return s_millis;
}

/* Sleep until ms milliseconds have passed, using the SysTick counter. */
void bsp_delay_ms(uint32_t ms) /* ms: how long to wait */
{
    uint32_t start = s_millis; /* timestamp when the wait began, ms */
    while ((uint32_t)(s_millis - start) < ms) {
        __WFI();
    }
}

/* Advance the millisecond counter. Called from SysTick_Handler. */
void bsp_systick_tick(void)
{
    s_millis++;
}

/* Switch SYSCLK from HSI to the 48 MHz PLL. */
void bsp_clock_init(void)
{
    /* 48 MHz: HSI (8 MHz) / 2 * PLLMUL 12. Flash: 1 wait state. */
    /* DS9773: above 24 MHz, 1 wait state and prefetch ON. */
    LL_FLASH_SetLatency(LL_FLASH_LATENCY_1);
    while (LL_FLASH_GetLatency() != LL_FLASH_LATENCY_1) {
    }
    LL_FLASH_EnablePrefetch();

    LL_RCC_HSI_Enable();
    while (!LL_RCC_HSI_IsReady()) {
    }
    LL_RCC_HSI_SetCalibTrimming(16);

#if defined(RCC_PLLSRC_PREDIV1_SUPPORT)
    LL_RCC_PLL_ConfigDomain_SYS(LL_RCC_PLLSOURCE_HSI_DIV_2, LL_RCC_PLL_MUL_12, LL_RCC_PREDIV_DIV_1);
#else
    LL_RCC_PLL_ConfigDomain_SYS(LL_RCC_PLLSOURCE_HSI_DIV_2, LL_RCC_PLL_MUL_12);
#endif

    LL_RCC_PLL_Enable();
    while (!LL_RCC_PLL_IsReady()) {
    }

    LL_RCC_SetAHBPrescaler(LL_RCC_SYSCLK_DIV_1);
    LL_RCC_SetAPB1Prescaler(LL_RCC_APB1_DIV_1);
    LL_RCC_SetSysClkSource(LL_RCC_SYS_CLKSOURCE_PLL);
    while (LL_RCC_GetSysClkSource() != LL_RCC_SYS_CLKSOURCE_STATUS_PLL) {
    }

    SystemCoreClock = SYSCLK_HZ;
}

/* Leave the named pins as analog inputs (high impedance). */
static void pin_analog(GPIO_TypeDef *port, uint32_t pins) /* port/pins: GPIO to leave analog Hi-Z */
{
    /* LL_GPIO_SetPinMode() accepts ONE pin only (it squares the pin mask);
     * an OR-ed mask corrupts MODER. Apply the mode pin by pin. */
    for (uint32_t pin = 1u; pin != 0u && pin <= 0x8000u; pin <<= 1) {
        if (pins & pin) {
            LL_GPIO_SetPinPull(port, pin, LL_GPIO_PULL_NO);
            LL_GPIO_SetPinMode(port, pin, LL_GPIO_MODE_ANALOG);
        }
    }
}

/* Push-pull output, driven low, so a gate or relay stays off. */
static void pin_out_pp_low(GPIO_TypeDef *port, uint32_t pin) /* port/pin: output driven low */
{
    LL_GPIO_ResetOutputPin(port, pin);
    LL_GPIO_SetPinOutputType(port, pin, LL_GPIO_OUTPUT_PUSHPULL);
    LL_GPIO_SetPinSpeed(port, pin, LL_GPIO_SPEED_FREQ_HIGH);
    LL_GPIO_SetPinPull(port, pin, LL_GPIO_PULL_NO);
    LL_GPIO_SetPinMode(port, pin, LL_GPIO_MODE_OUTPUT);
}

/* Digital input with no internal pull. The pin is driven on the board. */
static void pin_in_nopull(GPIO_TypeDef *port, uint32_t pin) /* port/pin: input, no pull */
{
    LL_GPIO_SetPinPull(port, pin, LL_GPIO_PULL_NO);
    LL_GPIO_SetPinMode(port, pin, LL_GPIO_MODE_INPUT);
}

/* Digital input with the MCU pull-up. Idle HIGH unless the board pulls LOW. */
static void pin_in_pullup(GPIO_TypeDef *port, uint32_t pin) /* port/pin: input with pull-up */
{
    LL_GPIO_SetPinPull(port, pin, LL_GPIO_PULL_UP);
    LL_GPIO_SetPinMode(port, pin, LL_GPIO_MODE_INPUT);
}

/* Safe GPIO setup while still on HSI, before the PLL is locked. */
void bsp_gpio_init(void)
{
    LL_AHB1_GRP1_EnableClock(LL_AHB1_GRP1_PERIPH_GPIOA |
                             LL_AHB1_GRP1_PERIPH_GPIOB |
                             LL_AHB1_GRP1_PERIPH_GPIOF);
    LL_APB1_GRP2_EnableClock(LL_APB1_GRP2_PERIPH_SYSCFG);

    /* Unused / NC stubs: analog high-Z. Do not touch SWDIO/SWCLK (PA13/PA14).
     * PA0 (pin 6) and PA15 (pin 25) are unconnected stubs. PF0/PF1 are NC. */
    pin_analog(GPIOF, LL_GPIO_PIN_0 | LL_GPIO_PIN_1);
    pin_analog(GPIOA, LL_GPIO_PIN_0 | LL_GPIO_PIN_15);

    /* Analog inputs (ADC): PA1=C_FB, PA2=NTC, PA3=DCBUS, PA5=BATT. */
    pin_analog(GPIOA, LL_GPIO_PIN_1 | LL_GPIO_PIN_2 | LL_GPIO_PIN_3 | LL_GPIO_PIN_5);

    /* Power-stage outputs start driven LOW (safe / off). AF is applied later
     * by the PWM modules when they start. */
    pin_out_pp_low(PIN_PWM_SINE_PORT, PIN_PWM_SINE_PIN);
    pin_out_pp_low(PIN_PWM_A_PORT,    PIN_PWM_A_PIN);
    pin_out_pp_low(PIN_PWM_B_PORT,    PIN_PWM_B_PIN);
    pin_out_pp_low(PIN_HB_A_PORT,     PIN_HB_A_PIN);
    pin_out_pp_low(PIN_HB_B_PORT,     PIN_HB_B_PIN);
    pin_out_pp_low(PIN_RLY_C_PORT,    PIN_RLY_C_PIN);
    pin_out_pp_low(PIN_RESET_C_ERR_PORT, PIN_RESET_C_ERR_PIN);
    pin_out_pp_low(PIN_FAN_PORT,      PIN_FAN_PIN);
    pin_out_pp_low(PIN_LED_PORT,      PIN_LED_PIN);
    pin_out_pp_low(PIN_BUZZ_PORT,     PIN_BUZZ_PIN);

    /* POWER_EN: keep converters / MCU rail alive. ASSUMPTION: active-HIGH. */
#if POWER_EN_ACTIVE_HIGH
    LL_GPIO_SetOutputPin(PIN_POWER_EN_PORT, PIN_POWER_EN_PIN);
#else
    LL_GPIO_ResetOutputPin(PIN_POWER_EN_PORT, PIN_POWER_EN_PIN);
#endif
    LL_GPIO_SetPinOutputType(PIN_POWER_EN_PORT, PIN_POWER_EN_PIN, LL_GPIO_OUTPUT_PUSHPULL);
    LL_GPIO_SetPinSpeed(PIN_POWER_EN_PORT, PIN_POWER_EN_PIN, LL_GPIO_SPEED_FREQ_LOW);
    LL_GPIO_SetPinPull(PIN_POWER_EN_PORT, PIN_POWER_EN_PIN, LL_GPIO_PULL_NO);
    LL_GPIO_SetPinMode(PIN_POWER_EN_PORT, PIN_POWER_EN_PIN, LL_GPIO_MODE_OUTPUT);

    /* Digital inputs. OPTO_FB and ERR_CURRENT are driven on the board.
     * 1CF is the board on/off switch: MCU pull-up, idle HIGH. */
    pin_in_nopull(PIN_OPTO_FB_PORT, PIN_OPTO_FB_PIN);
    pin_in_pullup(PIN_1CF_PORT,     PIN_1CF_PIN);
    pin_in_nopull(PIN_ERR_CURRENT_PORT, PIN_ERR_CURRENT_PIN);

    /* UART TX is configured in uart_init(). */
}

/* Start the 1 ms SysTick time base. */
void bsp_systick_init(void)
{
    s_millis = 0;
    SysTick_Config(SYSCLK_HZ / SYSTICK_HZ);
    NVIC_SetPriority(SysTick_IRQn, IRQ_PRIO_SYSTICK);
}

/* Busy-wait for a short pulse, used to clear the current-fault latch. */
void bsp_delay_us(uint32_t us) /* us: busy-wait length in microseconds */
{
    /* Cortex-M0: this loop is ~4 cycles/iter (NOP + subs + bne). 48 MHz / 4 = 12. */
    uint32_t iters = us * (SYSCLK_HZ / 1000000u / 4u); /* loop count for the delay */
    while (iters--) {
        __NOP();
    }
}

/* Force every power-stage pin low. Safe to call from HardFault or NMI. */
void bsp_force_outputs_safe(void)
{
    /* Raw, no LL: must work from HardFault. Enable GPIO clocks, drive the
     * power-stage pins low, then switch them to push-pull outputs so a
     * timer AF cannot float them (MOE=0 would otherwise go Hi-Z). */
    RCC->AHBENR |= RCC_AHBENR_GPIOAEN | RCC_AHBENR_GPIOBEN;
    __IO uint32_t dummy = RCC->AHBENR; /* read-back so the GPIO clock enable sticks */
    (void)dummy;

    /* PWM_SINE=PA4, PWM_A=PA7, PWM_B=PA8, RLY_C=PA12. Do not drop POWER_EN
     * (PB1) — the MCU rail should stay up. */
    GPIOA->BRR = (LL_GPIO_PIN_4 | LL_GPIO_PIN_7 | LL_GPIO_PIN_8 |
                  LL_GPIO_PIN_12);
    GPIOB->BRR = (LL_GPIO_PIN_3 | LL_GPIO_PIN_4);  /* H-BRIDGE-B, H-BRIDGE-A */

    /* MODER: 01 = output. Clear then set for the pins above. */
    GPIOA->MODER = (GPIOA->MODER & ~((3u << (4 * 2)) | (3u << (7 * 2)) |
                                     (3u << (8 * 2)) | (3u << (12 * 2))))
                   |  ((1u << (4 * 2)) | (1u << (7 * 2)) |
                       (1u << (8 * 2)) | (1u << (12 * 2)));
    GPIOB->MODER = (GPIOB->MODER & ~((3u << (3 * 2)) | (3u << (4 * 2))))
                   |  ((1u << (3 * 2)) | (1u << (4 * 2)));

    /* Drop TIM1 MOE so the advanced-timer output stage is off too. */
    TIM1->BDTR &= ~TIM_BDTR_MOE;
    TIM1->CCER &= ~TIM_CCER_CC1E;
    TIM3->CCER &= ~TIM_CCER_CC2E;   /* PWM_A is TIM3_CH2 */
    TIM14->CCER &= ~TIM_CCER_CC1E;
    TIM1->CR1 &= ~TIM_CR1_CEN;
    TIM3->CR1 &= ~TIM_CR1_CEN;
    TIM14->CR1 &= ~TIM_CR1_CEN;
}

/* Start the independent watchdog, about 2 s, frozen while debugging. */
void bsp_iwdg_init(void)
{
    /* Freeze IWDG while the core is halted at a breakpoint (ST-Link debug). */
    LL_APB1_GRP2_EnableClock(LL_APB1_GRP2_PERIPH_DBGMCU);
    LL_DBGMCU_APB1_GRP1_FreezePeriph(LL_DBGMCU_APB1_GRP1_IWDG_STOP);

    LL_RCC_LSI_Enable();
    while (!LL_RCC_LSI_IsReady()) {
    }

    LL_IWDG_Enable(IWDG);
    LL_IWDG_EnableWriteAccess(IWDG);
    LL_IWDG_SetPrescaler(IWDG, LL_IWDG_PRESCALER_64);
    LL_IWDG_SetReloadCounter(IWDG, IWDG_RELOAD);
    while (LL_IWDG_IsReady(IWDG) != 1) {
    }
    LL_IWDG_ReloadCounter(IWDG);
}

/* Reload the watchdog so a healthy 1 ms loop does not reset the MCU. */
void bsp_iwdg_kick(void)
{
    LL_IWDG_ReloadCounter(IWDG);
}
