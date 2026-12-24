#ifndef BSP_H
#define BSP_H

#include <stdint.h>

/* Switch SYSCLK to the 48 MHz PLL. */
void bsp_clock_init(void);
/* Safe GPIO setup while still on HSI, before the PLL. */
void bsp_gpio_init(void);
/* Start the 1 ms SysTick time base. */
void bsp_systick_init(void);

/* Millisecond tick, incremented in SysTick_Handler. */
uint32_t bsp_millis(void);
/* Sleep until ms milliseconds have passed. */
void     bsp_delay_ms(uint32_t ms);

/* Called from SysTick_Handler. */
void bsp_systick_tick(void);

/* Busy-wait. Accurate to ~a few percent at 48 MHz. Safe from any context. */
void bsp_delay_us(uint32_t us);

/* Independent watchdog, LSI, ~2 s timeout. Kick from the 1 ms loop. */
void bsp_iwdg_init(void);
/* Reload the watchdog from the 1 ms loop. */
void bsp_iwdg_kick(void);

/* Drive every power-stage pin low as GPIO. Safe from HardFault / NMI / EXTI. */
void bsp_force_outputs_safe(void);

#endif

