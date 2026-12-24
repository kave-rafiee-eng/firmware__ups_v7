#ifndef STM32F0XX_IT_H
#define STM32F0XX_IT_H

void NMI_Handler(void);              /* kill the power stage, then wait for the watchdog */
void HardFault_Handler(void);        /* kill the power stage, then wait for the watchdog */
void SVC_Handler(void);              /* unused */
void PendSV_Handler(void);           /* unused; there is no RTOS */
void SysTick_Handler(void);          /* 1 ms tick */
void EXTI4_15_IRQHandler(void);      /* line 5 is the overcurrent latch */
void TIM14_IRQHandler(void);         /* SPWM carrier, every 25 us */
void DMA1_Channel1_IRQHandler(void); /* ADC DMA; transfer-complete is unused */
void USART1_IRQHandler(void);        /* transmit-data-register empty */

#endif
