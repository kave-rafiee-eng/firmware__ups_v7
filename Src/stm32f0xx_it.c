#include "stm32f0xx_it.h"
#include "config.h"
#include "ll_inc.h"
#include "bsp.h"
#include "spwm.h"
#include "protect.h"
#include "uart_tx.h"
#include "adc_dma.h"

/* Non-maskable interrupt: kill the power stage and wait for the watchdog. */
void NMI_Handler(void)
{
    bsp_force_outputs_safe();
    while (1) {
    }
}

/* Hard fault: kill the power stage and wait for the watchdog. */
void HardFault_Handler(void)
{
    bsp_force_outputs_safe();
    while (1) {
    }
}

/* Supervisor call. Unused. */
void SVC_Handler(void)
{
}

/* PendSV. Unused; there is no RTOS. */
void PendSV_Handler(void)
{
}

/* 1 ms tick. */
void SysTick_Handler(void)
{
    bsp_systick_tick();
}

/* External interrupt lines 4..15. Line 5 is the overcurrent latch. */
void EXTI4_15_IRQHandler(void)
{
    if (LL_EXTI_IsActiveFlag_0_31(LL_EXTI_LINE_5) != 0u) {
        LL_EXTI_ClearFlag_0_31(LL_EXTI_LINE_5);
        protect_on_err_current_isr();
    }
}

/* SPWM carrier update, every 25 us. */
void TIM14_IRQHandler(void)
{
    if (LL_TIM_IsActiveFlag_UPDATE(TIM14)) {
        LL_TIM_ClearFlag_UPDATE(TIM14);
        spwm_on_update_isr();
    }
}

/* ADC DMA channel. Transfer-complete is unused in circular mode. */
void DMA1_Channel1_IRQHandler(void)
{
    if (LL_DMA_IsActiveFlag_TC1(DMA1)) {
        LL_DMA_ClearFlag_TC1(DMA1);
        adc_dma_on_tc_isr();
    }
    if (LL_DMA_IsActiveFlag_TE1(DMA1)) {
        LL_DMA_ClearFlag_TE1(DMA1);
    }
}

/* USART1 transmit-data-register empty. */
void USART1_IRQHandler(void)
{
    if (LL_USART_IsEnabledIT_TXE(USART1) && LL_USART_IsActiveFlag_TXE(USART1)) {
        uart_on_txe_isr();
    }
}
