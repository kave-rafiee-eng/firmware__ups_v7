# Firmware audit — 1 Dec 2026 (Asia/Tehran)

Reviewed against the assembled Control-sheet schematic (Altium PDF),
STM32F030x6 datasheet DS9773 Rev 5 (pin AF tables 12–13, flash wait states),
and RM0360 Rev 5 (TIM1/TIM3 ITRx, ADC calibration, EXTI, USART).

No new `.c` files were added; IWDG and the safe-output helper live in `bsp.c`.
The Keil `MDK-ARM/UPS_Firmware.uvprojx` file list is unchanged and still
consistent. GCC build after the fixes (`-O2`):

| | bytes | of |
|---|---:|---:|
| Flash (text+data) | **10150** (`.bin` 10152) | 32768 (31 %) |
| RAM static + reserved stack | 348 + 512 = **860** | 4096 (21 %) |

Previously reported size was 9522 flash; the increase is IWDG, safer start
paths, HardFault shutdown, and the corrected delay loop.

---

## Issues found and fixed

### 1. High — Vbus undervoltage tripped during a healthy soft-start
**File:** `Src/protect.c` (old test `duty > 2000 && vbus < 250 V`).
During the 400 ms Vbus ramp the PI can legitimately run a non-zero duty
while `vbus` is still below 250 V. That condition would declare `FAULT_VBUS_UV`
almost every backup attempt (the earlier claim that UV was “only after the
bus was up” was **wrong** — duty was used as a proxy and is not sufficient).
**Fix:** latch `s_bus_was_up` only once `vbus >= 280 V`, and trip UV only
after that.

### 2. High — Emergency cut left PWM pins Hi-Z for a few cycles
**Files:** `Src/pwm_pushpull.c:90`, `Src/spwm.c:74`.
TIM1 `MOE=0` with `OSSI=0` (reset default) **disables** the AF outputs
(Hi-Z), it does not force them low. The previous order cleared MOE first,
then switched the pin to GPIO. Gate pull-downs may not be fast enough to
prevent a brief half-bridge glitch.
**Fix:** drive the pin GPIO-low first, then drop MOE / CCxE / CEN.

### 3. High — GPIO safe states were programmed after PLL lock
**File:** `Src/main.c` (old order: `bsp_clock_init` then `bsp_gpio_init`).
After reset, STM32F0 pins are analog/Hi-Z. PLL lock happens with PWM_A/B,
PWM_SINE, unfolder and RLY_C still floating. Hardware 10 kΩ gate pull-downs
are the only protection in that window, but firmware should not rely on it.
**Fix:** `bsp_gpio_init()` now runs first, on HSI, then the clock is raised.

### 4. Medium — RESET_C_ERR pulse was much shorter than 200 µs
**File:** `Src/protect.c` (old `delay_us_rough`).
The loop comment claimed “~6 NOPs ≈ 1 µs”. At 48 MHz, 8 NOPs plus a
`while(us--)` is closer to 0.3 µs per count, so a “200 µs” pulse was
~60–70 µs. That can be tight for the PC817 (OP4) plus 74HC74 CLR.
**Fix:** `bsp_delay_us()` calibrated to ~4 cycles/iteration
(`us * 12` at 48 MHz). Used for the latch-reset pulse.

### 5. Medium — HardFault / NMI did not shut the power stage down
**File:** `Src/stm32f0xx_it.c`.
A fault exception left TIM1/TIM3/TIM14 running. **Fix:**
`bsp_force_outputs_safe()` (raw register writes: GPIO clocks, BRR, MODER
output, MOE/CCxE/CEN off) is called from both handlers before the spin.

### 6. Medium — No independent watchdog
**File:** `Src/bsp.c`, kicked from `main.c`.
A stuck 1 ms loop (or a runaway IRQ that never returns to main) would leave
the inverter running. **Fix:** IWDG on LSI, prescaler /64, reload 1250
(~2.0 s typ., 1.5–2.7 s over the LSI range). Kicked every 1 ms. Frozen in
debug halt (`DBGMCU` IWDG stop) so an ST-Link breakpoint does not reset
the MCU.

### 7. Medium — EXTI could race `pwm_pp_start` / `spwm_start`
**Files:** `Src/pwm_pushpull.c`, `Src/spwm.c`.
`s_running` was set only at the end of start(). An `ERR_CURRENT` EXTI in the
middle of start() would kill the timers, then the rest of `start()` would
re-enable them with `s_running = true`.
**Fix:** the start sequence runs under `__disable_irq()` / `__enable_irq()`.
A pending EXTI is serviced immediately afterwards and wins.

### 8. Medium — Dead code: SPWM amplitude was not held at 0 while Vbus lagged
**File:** `Src/control.c` (empty `if` that only had a comment).
The comment said “hold SPWM at 0 until the bus is close to the ramped
reference” but the body did nothing. Only the `vbus < Vbus_ref/2` test
actually zeroed the amplitude.
**Fix:** the lag test now sets `amp = 0`.

### 9. Low — ADC DMA buffer not `volatile`
**File:** `Src/adc_dma.c:6`.
DMA writes `s_raw[]`, the CPU reads it. Without LTO the compiler probably
reloaded through `adc_raw()`, but this is still incorrect C.
**Fix:** `static volatile uint16_t s_raw[]`.

### 10. Low — UART TX kick raced the TXE ISR
**File:** `Src/uart_tx.c` `kick_tx()`.
If TXEIE was already enabled, both the main thread and the ISR could pop
the same byte (telemetry corruption only, not a safety issue).
**Fix:** `kick_tx()` returns if TXEIE is already on; the ISR owns the drain.
(`s_head` / `s_tail` were already `volatile` — that earlier suspicion was
wrong.)

### 11. Low — Flash prefetch was off at 48 MHz
**File:** `Src/bsp.c` clock init.
DS9773: above 24 MHz use 1 wait state **and prefetch ON**. Latency was
already 1; prefetch was not. Functionally OK, slightly slower fetch.
**Fix:** wait for the latency bit, then `LL_FLASH_EnablePrefetch()`.

### 12. Low — TIM start did not issue an Update to load shadow registers
**Files:** `Src/pwm_pushpull.c`, `Src/spwm.c`.
ARR was written with preload still off, so the period was already correct.
CCR was 0 at reset anyway. This is hardening: generate UG, *then* write
the 180° TIM3 `CNT` (UG would otherwise clear it), then set CEN.

### 13. Low — USART1 clock source and TEACK not made explicit
**File:** `Src/uart_tx.c`.
Default source is PCLK, which is what we wanted (48 MHz, BRR ≈ 417,
error < 0.1 % at 115200 16×). Now set explicitly and wait for TEACK after
UE.

---

## Checked and confirmed correct (no change)

- **AF numbers** (DS9773 Tables 12–13): PA8 TIM1_CH1 = AF2, PA6 TIM3_CH1 = AF1,
  PA4 TIM14_CH1 = AF4, PB6 USART1_TX = AF0. ADC is additional-function on
  PA0/PA1/PA3/PA5 (IN0/IN1/IN3/IN5).
- **Clock tree:** HSI 8 MHz / 2 × PLLMUL 12 = 48 MHz, AHB=APB=1, timer clock
  = 48 MHz. Flash 1 WS.
- **TIM1 MOE** is set before the pins go to AF; TIM3 does not need MOE.
- **TIM1 / TIM3 sync:** RM0360 Table 48, TIM3 ITR0 = TIM1. TRGO = Enable
  (MMS), TIM3 SMS = Trigger. 180° via `TIM3->CNT = (ARR+1)/2 = 960` after UG.
- **Duty / dead-time:** ARR = 1919 (25 kHz). `duty_max` Q15 = 15400 → CCR = 901.
  TIM1 on `[0,901)`, TIM3 on `[960,1861)`. Both-off = 59 counts = **1.23 µs**
  (inside/just above the 0.8–1.2 µs band; safer). Preloaded CCR updates on
  each timer’s own Update, 180° apart; both duties are always ≤ 0.47, so a
  duty change cannot cause overlap. At start CCR = 0, so PWM mode 1 never
  asserts before CEN.
- **SPWM:** ARR = 1199 (40 kHz). 800 samples × 25 µs = 20 ms = 50 Hz. Quarter
  LUT indexing and Q15 scaling do not overflow `uint32_t` and keep peak duty
  < 100 %.
- **Unfolder** is updated in the TIM14 Update ISR from the same index; both-off
  windows of 12 samples (~300 µs) sit on the LUT zero crossings (0 and 400).
  CCR is preloaded (applies next period) — a 25 µs lag vs the GPIO, which is
  acceptable inside the 300 µs window.
- **ADC calibration** follows RM0360 12.3.2: ADEN = 0 and DMAEN = 0, then
  ADCAL, then configuration / DMAEN, then ADEN and start. Channel map
  CHSEL 0,1,3,5 is scanned in **channel-number order**, matching
  `ADC_IDX_IOUT, NTC, VBUS, VBAT`. Sample time 41.5 cycles at 24 MHz ≈ 1.73 µs
  is adequate for the ~2.2 kΩ Thevenin of the 47k/2.2k and 2×270k/2.2k
  dividers (BOM: R31=47k, R32=2.2k, R72=0.1 Ω).
- **Scaling constants** match those dividers (Vbat `×73800/4095` mV, Vbus
  `×3300×5422/(4095×22)` mV, Iout assuming gain = 1 on the 0.1 Ω shunt).
- **PI:** `int32_t` does not overflow for the configured gains and full-scale
  ADC; integral is clamped to `[0, duty_max×256]`.
- **EXTI5 / PB5:** `LL_SYSCFG_EXTI_LINE5` writes EXTICR2 nibble 1 (bits 7:4)
  = Port B, rising edge, NVIC priority 0 (highest on M0). Priorities:
  EXTI=0, TIM14=1, ADC=2, SysTick/UART=3.
- **LINE mode** still turns every power-stage output off and keeps POWER_EN
  on. Software trips (OT / Vbat) no longer increment the inverter retry
  counter while the inverter is off (they already blocked a start).
- **UART BRR** at 48 MHz / 115200 / 16× is correct.

---

## Remaining hardware-dependent risks (not silently “fixed” in software)

1. **PA6 vs BUZZ labelling** on the Control sheet — confirm PA6 is PWM_A
   and do not enable the buzzer until the net is traced (PA15 is still an
   unverified candidate).
2. **GateDrive polarity** (PWM_B → HIN, PWM_A → T3 → LIN). Invert macros
   exist; scope GA vs GB *before* transformer power.
3. **OPTO_FB / 1CF / POWER_EN / unfolder** polarities are documented
   assumptions in `config.h`.
4. **C_FB gain = 1** is assumed (shunt 0.1 Ω straight into PA0 through the
   1 kΩ/1 nF filter). If an un-noted amplifier is in the path, `IOUT_NUM`
   is wrong.
5. Between NRST release and `bsp_gpio_init()` there is still a short
   Hi-Z window (a few microseconds of startup). Gate pull-downs must hold
   the MOSFETs off; an IWDG reset re-opens that window.
6. **No AC voltage feedback** — Vout is feed-forward only. Amplitude and
   unfolder polarity have to be checked with a scope on the first run.
7. **IRF1404 40 V** and **DcToSin IR2104 /SD tied high** remain hardware
   limits. Firmware can only cut PWM_SINE in software; the EXTI path is
   the backstop and must be scoped.
8. PI gains, NTC B=3950 thresholds, foldback current and the 320 V
   reference are starting points and need a bench tune.
