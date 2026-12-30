/**
 * @file config.h
 * @brief Pin map, polarity, and all tunables for the STM32F030K6T6 UPS firmware.
 *
 * Pin assignments are taken from the assembled Control-sheet schematic
 * (Altium PDF, Nov 2026). Uncertainties are marked UNVERIFIED — confirm
 * on the bench before first power-up of the power stage.
 *
 * Comments are in English; keep this file the single source of truth.
 */
#ifndef CONFIG_H
#define CONFIG_H

#include "stm32f0xx.h"
#include <stdint.h>

/* -------------------------------------------------------------------------- */
/* System clock                                                               */
/* -------------------------------------------------------------------------- */
#define SYSCLK_HZ               48000000u   /* HSI/2 * PLLMUL12                */

/* -------------------------------------------------------------------------- */
/* Pin map — STM32F030K6T6 LQFP32                                             */
/* -------------------------------------------------------------------------- */
/*
 * Re-traced from the assembled Control sheet (Altium PDF, page 3) against
 * DS9773 Figure 8 (LQFP32 top view) on 1 Dec 2026. Pin *numbers* on the
 * symbol match the package.
 *
 *  1 VDD +3.3
 *  2 PF0  stub (NC)       analog
 *  3 PF1  stub (NC)       analog
 *  4 NRST                 hardware reset (R15=10k to +3.3, C11=1nF)
 *  5 VDDA +3.3
 *  6 PA0  stub (NC)       analog        — NOT C_FB
 *  7 PA1  C_FB / OUT_CURRENT   ADC_IN1  0.1 ohm shunt
 *  8 PA2  NTC                  ADC_IN2  10k to 3.3V, NTC to GND
 *  9 PA3  DCBUS_VFB            ADC_IN3  (2x270k + 2.2k) / 2.2k
 * 10 PA4  PWM_SINE             TIM14_CH1 AF4
 * 11 PA5  BATT_FB              ADC_IN5  47k / 2.2k
 * 12 PA6  BUZZ                 GPIO     (net BUZZ -> R12 -> T2 2N7002)
 * 13 PA7  PWM_A                TIM3_CH2 AF1   (was wrongly assigned to PA6)
 * 14 PB0  FAN                  GPIO
 * 15 PB1  POWER_EN             GPIO     (was wrongly treated as NC stub)
 * 16 VSS
 * 17 VDD +3.3
 * 18 PA8  PWM_B                TIM1_CH1 AF2
 * 19 PA9  LED                  GPIO
 * 20 PA10 OPTO_FB              GPIO input
 * 21 PA11 1CF                  GPIO input
 * 22 PA12 RLY_C                GPIO
 * 23 PA13 SWDIO
 * 24 PA14 SWCLK
 * 25 PA15 stub (NC)            analog   — not the buzzer
 * 26 PB3  H-BRIDGE-B           GPIO
 * 27 PB4  H-BRIDGE-A           GPIO
 * 28 PB5  ERR_CURRENT          EXTI5, active-HIGH
 * 29 PB6  TX                   USART1_TX AF0
 * 30 PB7  RESET_C_ERR          GPIO, active-HIGH
 * 31 BOOT0 hard GND
 * 32 VSS
 *
 * Why TIM3_CH2 and not TIM1_CH1N: PA7 AF2 is TIM1_CH1N (complement of
 * PWM_B). Complementary PWM would give CH1N ≈ 1-duty, so one phase would
 * be on ~53% when the other is 47% — wrong for a push-pull (equal duty
 * ≤0.47, 180 deg, both-off dead-time). TIM3_CH2 AF1 as a slave of TIM1
 * keeps the existing 180 deg CNT offset and software dead-time.
 */

/* Analog */
#define PIN_C_FB_PORT           GPIOA
#define PIN_C_FB_PIN            LL_GPIO_PIN_1
#define ADC_CH_C_FB             LL_ADC_CHANNEL_1

#define PIN_NTC_PORT            GPIOA
#define PIN_NTC_PIN             LL_GPIO_PIN_2
#define ADC_CH_NTC              LL_ADC_CHANNEL_2

#define PIN_DCBUS_PORT          GPIOA
#define PIN_DCBUS_PIN           LL_GPIO_PIN_3
#define ADC_CH_DCBUS            LL_ADC_CHANNEL_3

#define PIN_BATT_PORT           GPIOA
#define PIN_BATT_PIN            LL_GPIO_PIN_5
#define ADC_CH_BATT             LL_ADC_CHANNEL_5

/* PWM_SINE — TIM14_CH1 */
#define PIN_PWM_SINE_PORT       GPIOA
#define PIN_PWM_SINE_PIN        LL_GPIO_PIN_4
#define PIN_PWM_SINE_AF         LL_GPIO_AF_4

/* PWM_A — TIM3_CH2 on PA7 (AF1). Not TIM1_CH1N (see pin-map comment). */
#define PIN_PWM_A_PORT          GPIOA
#define PIN_PWM_A_PIN           LL_GPIO_PIN_7
#define PIN_PWM_A_AF            LL_GPIO_AF_1

/* PWM_B — TIM1_CH1 on PA8 */
#define PIN_PWM_B_PORT          GPIOA
#define PIN_PWM_B_PIN           LL_GPIO_PIN_8
#define PIN_PWM_B_AF            LL_GPIO_AF_2

/*
 * Output polarity of the timer channels (LL_GPIO is always push-pull AF).
 * 0 = active-high (CNT < CCR => pin HIGH). GateDrive: PWM_B -> HIN,
 * PWM_A -> T3 inverter -> LIN. CONFIRM GA/GB dead-time with a scope
 * before applying transformer power; invert here if a half is reversed.
 */
#define PWM_A_OUTPUT_POLARITY_INVERT    0
#define PWM_B_OUTPUT_POLARITY_INVERT    0

/* FAN — PB0 (package pin 14) */
#define PIN_FAN_PORT            GPIOB
#define PIN_FAN_PIN             LL_GPIO_PIN_0

/* POWER_EN — PB1 (package pin 15).
 * ASSUMPTION: active-HIGH enables the converters / Q9 / MT3608 path.
 * Held asserted while 1CF is HIGH and the 3-minute run timer has not expired.
 * Released (board off) when 1CF goes LOW or the run timer expires.
 * HardFault / NMI still leave POWER_EN asserted so IWDG can reset the MCU.
 * Confirm EN1/EN2 vs POWER_EN on the PowerLowVoltage sheet before relying on it.
 */
#define PIN_POWER_EN_PORT       GPIOB
#define PIN_POWER_EN_PIN        LL_GPIO_PIN_1
#define POWER_EN_ACTIVE_HIGH    1

/* LED */
#define PIN_LED_PORT            GPIOA
#define PIN_LED_PIN             LL_GPIO_PIN_9
#define LED_ACTIVE_HIGH         1

/* OPTO_FB — mains-present feedback from the line optocoupler.
 * The opto is driven from one half-cycle of the mains, so while mains is
 * present OPTO_FB is a 50 Hz pulse train (active a few ms, idle ~10–18 ms).
 * ASSUMPTION: HIGH during that half-cycle. Invert if the bench disagrees.
 */
#define PIN_OPTO_FB_PORT        GPIOA
#define PIN_OPTO_FB_PIN         LL_GPIO_PIN_10
#define OPTO_FB_HIGH_MEANS_MAINS    1

/* 1CF — PA11, board on/off switch. MCU internal pull-up enabled.
 * HIGH = board runs (POWER_EN held on).
 * LOW  = MCU releases POWER_EN so the board turns off.
 * Schematic originally: 24 V input, R13=1k, Z1=3.3V clamp, R14=10k to GND.
 * If R14 is still fitted, the 10k pull-down wins over the MCU pull-up.
 */
#define PIN_1CF_PORT            GPIOA
#define PIN_1CF_PIN             LL_GPIO_PIN_11
#define CF1_HIGH_ALLOWS_INVERTER    1
#define CF1_DEBOUNCE_MS         30u     /* switch debounce */

/* Normal-run timer: after this the MCU releases POWER_EN and the board turns off.
 * Warning beeps start BOARD_RUN_WARN_MS before the timeout.
 */
#define BOARD_RUN_TIMEOUT_MS    180000u /* 3 minutes */
#define BOARD_RUN_WARN_MS       20000u  /* beep during the last 20 s */

/* RLY_C — transfer relay. Kaveh: active HIGH. */
#define PIN_RLY_C_PORT          GPIOA
#define PIN_RLY_C_PIN           LL_GPIO_PIN_12
#define RLY_C_ACTIVE_HIGH       1

/* H-bridge unfolder */
#define PIN_HB_A_PORT           GPIOB
#define PIN_HB_A_PIN            LL_GPIO_PIN_4
#define PIN_HB_B_PORT           GPIOB
#define PIN_HB_B_PIN            LL_GPIO_PIN_3
/* 0 = H-BRIDGE-A high during the positive LUT half (samples 0..399).
 * Swap on the bench if the output polarity is inverted.
 */
#define UNFOLDER_A_IS_POSITIVE  1

/* ERR_CURRENT — active HIGH into the MCU (from 74HC74 Q). EXTI rising. */
#define PIN_ERR_CURRENT_PORT    GPIOB
#define PIN_ERR_CURRENT_PIN     LL_GPIO_PIN_5
#define ERR_CURRENT_ACTIVE_HIGH 1

/* USART1_TX on PB6, AF0 */
#define PIN_UART_TX_PORT        GPIOB
#define PIN_UART_TX_PIN         LL_GPIO_PIN_6
#define PIN_UART_TX_AF          LL_GPIO_AF_0
#define UART_BAUD               115200u

/* RESET_C_ERR — Kaveh: active HIGH (through OP4 to 74HC74 /CLR). */
#define PIN_RESET_C_ERR_PORT    GPIOB
#define PIN_RESET_C_ERR_PIN     LL_GPIO_PIN_7
#define RESET_C_ERR_ACTIVE_HIGH 1

/* Buzzer: net BUZZ on PA6 (package pin 12), via R12 and T2.
 * Short chirps only.
 * Battery voltage: two chirps, then a long pause. Silent in LINE.
 * Short circuit / overcurrent: three quicker chirps, then a pause.
 * Run-timeout warning: two chirps, then a short pause, including LINE.
 */
#define BUZZ_ENABLED            1
#define PIN_BUZZ_PORT           GPIOA
#define PIN_BUZZ_PIN            LL_GPIO_PIN_6
#define BUZZ_ACTIVE_HIGH        1
#define BUZZ_CHIRP_MS           50u     /* battery chirp on-time */
#define BUZZ_GAP_MS             80u     /* gap between battery chirps */
#define BUZZ_PAUSE_BAT_MS       2500u   /* silence after the battery pair */
#define BUZZ_OC_CHIRP_MS        40u     /* short-circuit chirp on-time */
#define BUZZ_OC_GAP_MS          50u     /* gap between short-circuit chirps */
#define BUZZ_PAUSE_OC_MS        1800u   /* silence after the OC triple */
#define BUZZ_TO_CHIRP_MS        60u     /* timeout-warning chirp on-time */
#define BUZZ_TO_GAP_MS          80u     /* gap between the two timeout chirps */
#define BUZZ_PAUSE_TO_MS        400u    /* silence after the timeout pair */

/* -------------------------------------------------------------------------- */
/* Push-pull PWM  (TIM1 + TIM3, 25 kHz per phase, 180 deg, software dead-time)*/
/* -------------------------------------------------------------------------- */
#define PUSHPULL_FREQ_HZ        25000u
/* ARR = SYSCLK / F - 1 = 1919.  Period = 40 us. */
#define PUSHPULL_ARR            ((SYSCLK_HZ / PUSHPULL_FREQ_HZ) - 1u)
/* duty_max = 0.47 => off-time per half = 0.53 * 40 us = 21.2 us overlap-free;
 * phase shift of 180 deg + 0.47/0.47 leaves 1.2 us of both-off
 * (0.03 * 40 us = 1.2 us). Allowed band 0.8..1.2 us.
 */
#define PUSHPULL_DUTY_MAX_Q15   15400u  /* 0.47 * 32768                    */
#define PUSHPULL_DUTY_MIN_Q15   0u
#define PUSHPULL_SOFTSTART_MS   400u    /* ramp duty from 0 to PI output    */

/* -------------------------------------------------------------------------- */
/* SPWM  (TIM14_CH1, 40 kHz carrier, 50 Hz sine, 800 samples / cycle)         */
/* -------------------------------------------------------------------------- */
#define SPWM_FREQ_HZ            40000u
#define SPWM_ARR                ((SYSCLK_HZ / SPWM_FREQ_HZ) - 1u)  /* 1199  */
#define MAINS_FREQ_HZ           50u
#define SPWM_SAMPLES_PER_CYCLE  (SPWM_FREQ_HZ / MAINS_FREQ_HZ)     /* 800   */
#define SPWM_DUTY_MAX_Q15       31129u  /* ~0.95, leaves headroom           */
/* Amplitude is further scaled by Vbus feed-forward.                       */

/* Unfolder both-off window around each LUT zero-crossing, in samples.
 * 12 samples * 25 us = 300 us. Covers PC817 delay (~20-50 us) plus IR2104.
 */
#define UNFOLDER_DEADTIME_SAMPLES   12u

/* -------------------------------------------------------------------------- */
/* ADC / measurement                                                          */
/* -------------------------------------------------------------------------- */
#define ADC_VREF_MV             3300u
#define ADC_FULL_SCALE          4095u

/* Vbat = adc * 3.3 * (47k+2.2k)/2.2k / 4095  =>  adc * 73800 / 4095  (mV)  */
#define VBAT_NUM                73800u
#define VBAT_DEN                4095u

/* Vbus = adc * 3.3 * (270k+270k+2.2k)/2.2k / 4095
 *      = adc * 3300 * 5422 / (4095 * 22)  ≈ adc * 198.608  (mV)
 * Integer: (adc * 3300 * 5422) / (4095 * 22)
 */
#define VBUS_NUM                (3300u * 5422u)
#define VBUS_DEN                (4095u * 22u)

/* Iout through 0.1 ohm, gained 1x into ADC (C_FB = I*0.1 V):
 * I_mA = adc * 3300 / 0.1 / 4095 = adc * 33000 / 4095
 */
#define IOUT_NUM                33000u
#define IOUT_DEN                4095u

/* NTC: 10k pull-up to 3.3 V, NTC to GND. B=3950, R25=10k — ASSUMED.
 * Lower ADC => hotter. Thresholds in raw ADC counts (tune on the bench).
 * ~47 C => ADC ~1600; ~68 C => ADC ~800  (for B=3950, 10k/10k).
 */
#define NTC_FAN_ON_ADC          1600u
#define NTC_FAN_OFF_ADC         1800u   /* hysteresis                    */
#define NTC_TRIP_ADC            800u
#define NTC_RECOVER_ADC         1000u

/* Filtered-measure time constant, 1 ms tick IIR: y += (x-y)/K */
#define MEAS_IIR_SHIFT          3u      /* K = 8, tau ~ 8 ms               */

/* -------------------------------------------------------------------------- */
/* Control loops (integer PI, 1 ms tick)                                      */
/* -------------------------------------------------------------------------- */
/* Vbus reference. Soft-start ramps to this. Typical 320-330 V.              */
#define VBUS_REF_MV             320000u
#define VBUS_SOFTSTART_MV_PER_MS  800u  /* 0 -> 320 V in 400 ms            */

/* PI gains are Q8 (value / 256). Tune on the bench.
 * duty_q15 += Kp * err_V / 256 + Ki_acc
 */
#define VBUS_KP_Q8              40      /* conservative starting point     */
#define VBUS_KI_Q8              8
#define VBUS_INTEGRAL_MAX_Q15   ((int32_t)PUSHPULL_DUTY_MAX_Q15 * 256)

/* Software overcurrent: filtered Iout above this cuts the inverter and
 * raises FAULT_OVERCURRENT. Amplitude is not reduced before the trip. */
#define IOUT_OC_MA              2300u   /* 1.6 A                           */

/* Nominal Vbus used for SPWM amplitude feed-forward (Vnom / Vmeas).        */
#define VBUS_FF_NOM_MV          320000u
#define VBUS_FF_MIN_MV          200000u /* clamp the divider               */

/* Battery limits (12 V lead-acid). */
#define VBAT_UV_MV              8500u
#define VBAT_UV_RECOVER_MV      11500u
#define VBAT_OV_MV              15000u
/* Push-pull duty feed-forward: scale PI duty by VBAT_NOM / Vbat.
 * At 11 V the same duty makes less bus voltage than at 12 V, so the
 * loop would otherwise sit at the 0.47 cap with Vbus well below 320 V. */
#define VBAT_NOM_MV             12000u
#define VBAT_FF_MIN_MV          8000u  /* clamp; never divide by a dead reading */

/* Vbus over-voltage hardware is independent; firmware also trips. */
#define VBUS_OV_MV              360000u
#define VBUS_UV_RUN_MV          250000u /* drop out of RUN if bus collapses */

/* -------------------------------------------------------------------------- */
/* Protection                                                                 */
/* -------------------------------------------------------------------------- */
#define PROTECT_RETRY_MAX       3u
#define PROTECT_RETRY_WINDOW_MS 30000u
#define PROTECT_LATCH_RESET_US  200u    /* RESET_C_ERR high pulse width     */
#define PROTECT_RETRY_DELAY_MS  1500u   /* wait after a fault before retry  */

/* -------------------------------------------------------------------------- */
/* Line / state machine                                                       */
/* -------------------------------------------------------------------------- */
#define LINE_LOSS_TIMEOUT_MS    30u     /* no half-cycle pulse this long => mains lost */
#define LINE_TRANSFER_DELAY_MS  20u     /* extra delay before asserting RLY */

/* In LINE (mains present) the MCU holds every power-stage output off/safe
 * and only monitors OPTO_FB / 1CF / battery / NTC. POWER_EN stays ON
 * while 1CF is HIGH and the 3-minute run timer has not expired.
 */

/* UART telemetry period */
#define TELEMETRY_PERIOD_MS     1000u

/* LED patterns (1 ms tick) */
#define LED_LINE_PERIOD_MS      1000u   /* slow blink                      */
#define LED_BACKUP_PERIOD_MS    200u    /* fast blink                      */
#define LED_FAULT_PERIOD_MS     80u

/* IWDG: LSI ~40 kHz / 64, reload 1250 => typ. 2.0 s (1.5–2.7 s over LSI range). */
#define IWDG_RELOAD             1250u

/* SysTick = 1 ms */
#define SYSTICK_HZ              1000u

/* IRQ priorities (0 = highest on Cortex-M0, 0..3 implemented) */
#define IRQ_PRIO_EXTI           0u
#define IRQ_PRIO_SPWM           1u
#define IRQ_PRIO_ADC            2u
#define IRQ_PRIO_SYSTICK        3u
#define IRQ_PRIO_UART           3u

/* -------------------------------------------------------------------------- */
/* Bench test mode                                                            */
/* -------------------------------------------------------------------------- */
/*
 * Set TEST_PWM_ONLY to 1, rebuild and flash, to drive the power-stage
 * PWMs open-loop: push-pull (PA7 = PWM_A, PA8 = PWM_B) at 25 kHz, 180 deg,
 * plus SPWM (PA4) and the 50 Hz unfolder (PB4/PB3). Relay and the state
 * machine stay off. Use this on the bench (no transformer / current-limited).
 * Leave 0 for normal UPS operation.
 *
 * Duty and amplitude are Q15 (32768 = 100%). Push-pull is clamped to
 * PUSHPULL_DUTY_MAX_Q15; SPWM is clamped to SPWM_DUTY_MAX_Q15.
 */
#ifndef TEST_PWM_ONLY
#define TEST_PWM_ONLY           0
#endif
#define TEST_PWM_DUTY_Q15       32768   /* clamped to PUSHPULL_DUTY_MAX_Q15 */
#define TEST_SPWM_AMP_Q15       31129u  /* ~0.95, same cap as normal SPWM   */

#endif /* CONFIG_H */
