# UPS Firmware — Project Context for Humans and AI

Offline ~300 W UPS control firmware for **STM32F030K6T6**.

**Source of truth:** this file and `Inc/config.h`, checked against the
assembled Altium schematic (`Control.SchDoc` = PDF page 3) and the
**current** tree under `Src/` / `Inc/` after the 1 Dec 2026 pin-map
correction.

> **Do not copy pin assignments from** `docs/FIRMWARE_GUIDE.md`,
> `REVIEW.md`, or `../firmware_plan.md`. Those documents still describe
> the pre-correction map (PWM_A on PA6, FAN on PA7, POWER_EN on PB0,
> C_FB on PA0, BUZZ as an unverified PA15 candidate). If they disagree
> with this file or `config.h`, this file wins.

---

## 1. Project overview

A 12 V lead-acid, offline / standby UPS (isolation is **not** a design
goal; optocouplers only separate noisy or high-voltage sections).

**Power chain (inverter path, MCU-controlled):**

1. 12 V battery.
2. Push-pull step-up: four **IRF1404** (Q5–Q8, 40 V) driven from the
   GateDrive sheet (**EG2131**, PWM_B → HIN, PWM_A → inverter **T3** →
   LIN), two **EI33** transformers.
3. Secondary rectified by **MUR460** into a ~310–330 V DC bus (firmware
   regulates toward 320 V).
4. SPWM buck: **IR2104** (DcToSin sheet), MOSFET pair, inductor **L2**,
   carrier 40 kHz, produces a unipolar rectified sine.
5. 50 Hz H-bridge unfolder (two **IR2104** + optos) flips alternate
   half-cycles into AC.
6. Transfer relays (**REL1 / REL2**, command net `RLY_C`) connect the
   load to inverter AC in BACKUP, and must stay off while mains is
   present. There is **no** AC voltage sense or PLL; the inverter is
   never paralleled with the mains.

**Charger:** isolated **DK912** flyback, independent of the MCU. The
DK912 pinout on the schematic is known to be wrong; firmware does not
control or “fix” the charger.

**Mains detect:** line optocoupler → net `OPTO_FB`. The opto is driven
from one half-cycle of the mains, so `OPTO_FB` is a 50 Hz pulse train
while mains is present. Firmware treats a recent pulse as mains present
and declares mains lost only after `LINE_LOSS_TIMEOUT_MS` with no pulse.

**Current fault:** shunt / **LM311** (IC5) clocks a **74HC74** (IC4)
latch. The latch disables the unfolder IR2104 `/SD` pins and raises
`ERR_CURRENT` to the MCU. The DcToSin IR2104 `/SD` is **tied to +5G**,
so firmware must itself force `PWM_SINE` low on a fault.

---

## 2. MCU and toolchain

| Item | Value |
|---|---|
| Device | STM32F030K6T6, LQFP32, 32 KB Flash, 4 KB SRAM |
| Clock | HSI 8 MHz / 2 × PLLMUL 12 → **48 MHz** SYSCLK; AHB=APB=1; Flash 1 WS + prefetch |
| Drivers | CMSIS + STM32F0 **LL** only — **no HAL, no RTOS** |
| GCC | `Makefile`, `arm-none-eabi-gcc`, nano+nosys, `-nostartfiles` |
| Keil | `MDK-ARM/UPS_Firmware.uvprojx`, Device `STM32F030K6Tx`, ARM Compiler 6 (armclang), defines `STM32F030x6` and `USE_FULL_LL_DRIVER`, Pack `Keil::STM32F0xx_DFP`, ST-Link, hex on |
| Memory | Linker / startup: Flash 32 K @ `0x08000000`, RAM 4 K @ `0x20000000`, stack 512 B, heap 0 |
| Boot | BOOT0 hard-tied to GND; program and debug via SWD only (PA13/PA14) |

Typical GCC size after the pin-map fix: **text+data ≈ 10174 / 32768**
(~31% Flash); static `.bss` ≈ 344 B + 512 B reserved stack.

---

## 3. Full MCU pin map

Package pin numbers follow DS9773 Figure 8 (LQFP32 top view) and the
numbers drawn on the Control-sheet symbol (they match).

Direction is from the MCU’s point of view. After reset, STM32F0 pins
are analog / Hi-Z until `bsp_gpio_init()` runs (still on HSI, **before**
the PLL). Gate pull-downs on the board must hold MOSFETs off in that
window (and again after an IWDG reset).

| Pin | Port | Net | Connected to (schematic) | Dir | Peripheral / AF | Active | Safe / reset notes |
|---:|---|---|---|---|---|---|---|
| 1 | VDD | +3.3 | 3.3 V rail | PWR | — | — | |
| 2 | PF0 | *(stub)* | Unconnected on Control sheet | — | Analog | — | NC; analog Hi-Z |
| 3 | PF1 | *(stub)* | Unconnected | — | Analog | — | NC; analog Hi-Z |
| 4 | NRST | NRST | R15 = 10 k to +3.3, C11 = 1 nF; NRST pad | I | Reset | Low = reset | Hardware only |
| 5 | VDDA | +3.3 | ADC analog supply | PWR | — | — | |
| 6 | PA0 | *(stub)* | Unconnected — **not** C_FB | — | Analog | — | NC; do not treat as current sense |
| 7 | PA1 | C_FB (= OUT_CURRENT on H-bridge sheet) | 0.1 Ω output shunt, assumed gain 1, into ADC (RC filter on that path) | I | ADC_IN1 | — | Analog input |
| 8 | PA2 | NTC | NTC1 to GND, R17 = 10 k pull-up to +3.3, C12 | I | ADC_IN2 | Lower ADC = hotter | Analog input |
| 9 | PA3 | DCBUS_VFB | Bus divider 2×270 k + 2.2 k / 2.2 k (R53–R55 / 2.2 k) | I | ADC_IN3 | — | Analog input |
| 10 | PA4 | PWM_SINE | DcToSin **IR2104** IN. That driver’s `/SD` is hard-tied to **+5G** | O | TIM14_CH1 **AF4** | High = PWM on | GPIO **LOW** until `spwm_start`; emergency: GPIO LOW first |
| 11 | PA5 | BATT_FB | Battery divider R31 = 47 k / R32 = 2.2 k | I | ADC_IN5 | — | Analog input |
| 12 | PA6 | BUZZ | R12 = 100 Ω → T2 **2N7002** → BZ1 | O | GPIO | High turns T2 on (`BUZZ_ACTIVE_HIGH`) | GPIO LOW; `BUZZ_ENABLED` defaults to 0 (no beep logic) |
| 13 | PA7 | PWM_A | GateDrive: through inverter **T3** to **LIN** of **EG2131** | O | TIM3_CH2 **AF1** | High = PWM on (`PWM_A_OUTPUT_POLARITY_INVERT` = 0) | GPIO **LOW** until `pwm_pp_start`. **Not** TIM1_CH1N |
| 14 | PB0 | FAN | FAN connector | O | GPIO | High = on | GPIO LOW |
| 15 | PB1 | POWER_EN | PowerLowVoltage: assumed enable for converters / Q9 / **MT3608** (IC3). Confirm EN path on that sheet | O | GPIO | Assumed **active HIGH** | Kept **asserted** (including LINE and HardFault) so the 3.3 V rail does not collapse |
| 16 | VSS | GND | Ground | PWR | — | — | |
| 17 | VDD | +3.3 | 3.3 V rail | PWR | — | — | |
| 18 | PA8 | PWM_B | GateDrive: **HIN** of **EG2131** | O | TIM1_CH1 **AF2** | High = PWM on | GPIO **LOW** until `pwm_pp_start`; TIM1 needs **MOE** |
| 19 | PA9 | LED | R16 = 470 Ω → LED1 | O | GPIO | Active HIGH | Status blink |
| 20 | PA10 | OPTO_FB | Mains-present optocoupler, half-cycle 50 Hz pulses | I | GPIO, no pull | Assumed HIGH = mains half-cycle | Externally driven |
| 21 | PA11 | 1CF | 24 V external input; R13 = 1 k, Z1 = 3.3 V clamp, R14 = 10 k, C10. No MCU pull-up | I | GPIO, no pull | Assumed HIGH = allow inverter | Externally driven |
| 22 | PA12 | RLY_C | Transfer-relay command (REL1/REL2 path) | O | GPIO | **Active HIGH** (confirmed) | GPIO LOW (relay off) in LINE and all safe states |
| 23 | PA13 | SWDIO | SWD / `prog1` header | I/O | SWD | — | **Do not reconfigure** |
| 24 | PA14 | SWCLK | SWD / `prog1` header | I | SWD | — | **Do not reconfigure** |
| 25 | PA15 | *(stub)* | Unconnected — **not** the buzzer | — | Analog | — | NC |
| 26 | PB3 | H-BRIDGE-B | Unfolder, via slow opto + **IR2104** | O | GPIO | See `UNFOLDER_A_IS_POSITIVE` | GPIO LOW; never both legs on |
| 27 | PB4 | H-BRIDGE-A | Unfolder, via slow opto + **IR2104** | O | GPIO | | GPIO LOW |
| 28 | PB5 | ERR_CURRENT | From 74HC74 latch via OP5 (4.7 k pull-up to 3.3 V). Normal: LOW; fault: HIGH | I | EXTI5 rising, no pull | **Active HIGH** | Fast-fault ISR |
| 29 | PB6 | TX | USART1 telemetry (no RX wire on this USART; PB7 is RESET) | O | USART1_TX **AF0** | — | 115200 8N1, TX only |
| 30 | PB7 | RESET_C_ERR | Through OP4 to 74HC74 `/CLR` | O | GPIO | **Active HIGH** (confirmed) | Held LOW; 200 µs HIGH pulse to clear the latch (thread only, never from ISR) |
| 31 | BOOT0 | GND | Hard tied to ground | I | Boot | — | Always boot from Flash |
| 32 | VSS | GND | Ground | PWR | — | — | |

**Why not TIM1 complementary on PA7?** PA7 AF2 is `TIM1_CH1N`. Complementary
PWM would make that pin ≈ `1 − duty`, so at duty 0.47 the other phase
would be on ~0.53. Push-pull needs **equal** duty ≤ 0.47, 180° apart, with
a both-off gap. The firmware therefore uses **TIM3_CH2 AF1** as a slave
of TIM1, same as the previous TIM3 scheme, only the channel and pin
changed (CH2 / PA7 instead of CH1 / PA6).

---

## 4. Peripheral and resource allocation

| Resource | Use | Key numbers |
|---|---|---|
| **HSI + PLL** | SYSCLK | 8 MHz / 2 × 12 = **48 MHz**. Timer clocks = 48 MHz (APB prescaler 1; do not set APB ÷2 without rewriting every ARR) |
| **TIM1** | PWM_B master, PA8 CH1 AF2 | 25 kHz, ARR = `48e6/25e3 − 1 = 1919`, edge-aligned, PWM mode 1, preload, TRGO = **Enable**, **MOE** required |
| **TIM3** | PWM_A slave, PA7 CH2 AF1 | Same ARR/PWM, SMS = **Trigger**, TS = **ITR0** (TIM1, RM0360 Table 48). After UG, `CNT1 = 0`, `CNT3 = (ARR+1)/2 = 960` for 180°. Always start/stop through `pwm_pp_*` **together** with TIM1 |
| Push-pull duty / dead-time | Software | `PUSHPULL_DUTY_MAX_Q15 = 15400` ≈ 0.47 → CCR max = 901. Both-off ≈ 59 counts ≈ **1.23 µs** (target band 0.8–1.2 µs) |
| **TIM14** | SPWM carrier, PA4 CH1 AF4 | 40 kHz, ARR = 1199. Update IRQ every 25 µs. 800 samples / 50 Hz period. Quarter-wave LUT in `sine_lut.h` (200 pts, Q15). Amplitude Q15, cap `SPWM_DUTY_MAX_Q15 = 31129` ≈ 0.95 (IR2104 bootstrap) |
| Unfolder | GPIO PB4 / PB3, *not* a timer | Driven from the TIM14 ISR via `unfolder_update_from_index`. Both-off window `UNFOLDER_DEADTIME_SAMPLES = 12` → 300 µs around LUT indices 0 and 400 |
| **TIM15 / TIM16 / TIM17** | Unused | Do not steal TIM14; TIM1 CH1N is unused on purpose |
| **ADC1** | Continuous scan, software trigger | Clock PCLK/2 = 24 MHz, 12-bit, 41.5-cycle sample. Channels **IN1, IN2, IN3, IN5** (C_FB, NTC, DCBUS, BATT). F0 hardware scans in **channel-number order**, which matches enum `ADC_IDX_*` 0..3 |
| **DMA1 Ch1** | ADC circular, 16-bit | Buffer `s_raw[4]`, volatile. TC IRQ left unused |
| Scaling (integer) | `measure.c` | `Vbat_mV = adc × 73800 / 4095`; `Vbus_mV = adc × (3300×5422) / (4095×22)` (uint64); `I_mA = adc × 33000 / 4095` (gain=1 assumed). IIR: `y += (x−y)/8` (`MEAS_IIR_SHIFT = 3`) |
| **EXTI5** | `ERR_CURRENT` on PB5 | Rising edge, `EXTICR` port B (line 5 → EXTICR2), NVIC EXTI4_15, priority **0** |
| **USART1** | TX only, PB6 AF0 | 115200 8N1, PCLK, BRR ≈ 417, TXE IRQ prio 3, ring buffer 256 B. No RX pin available (PA10 is OPTO_FB, PB7 is RESET) |
| **IWDG** | Hang recovery | LSI / 64, reload 1250 ≈ **2 s** typical (≈1.5–2.7 s over LSI spread). Kicked every 1 ms. Frozen in debug halt (`DBG_IWDG_STOP`) |
| **SysTick** | 1 ms time base | Priority 3; `bsp_millis()` |

---

## 5. Firmware structure and public API

```
firmware/
  Inc/config.h          Pin map, polarity, every tunable (edit here)
  Src/main.c            Boot order, 1 ms loop, TEST_PWM_ONLY branch
  Src/bsp.c             Clock, safe GPIO, SysTick, delay, IWDG, HardFault kill
  Src/io.c              Logical GPIO (active-high/low macros)
  Src/pwm_pushpull.c    TIM1 + TIM3 push-pull
  Src/spwm.c            TIM14 SPWM + LUT index
  Inc/sine_lut.h        Quarter-wave Q15 table
  Src/unfolder.c        50 Hz GPIO H-bridge
  Src/adc_dma.c         ADC + DMA
  Src/measure.c         Raw → mV / mA + IIR
  Src/control.c         Vbus PI, soft-start, SPWM feed-forward
  Src/protect.c         EXTI OC, software trips, latch pulse, retry/lockout
  Src/line.c            OPTO_FB half-cycle pulse timeout
  Src/state_machine.c   States, LED, fan, relay timing
  Src/uart_tx.c         Telemetry
  Src/stm32f0xx_it.c    IRQ / NMI / HardFault
  Src/syscalls.c        GCC `_init`/`_fini` stubs only (not in the Keil project)
  startup/              GCC assembler startup
  MDK-ARM/              Keil project + ARM-syntax startup (same stack/heap)
  linker/               GCC linker script
  Drivers/              CMSIS + LL sources/headers
```

| Module | Key public functions |
|---|---|
| `bsp` | `bsp_gpio_init`, `bsp_clock_init`, `bsp_systick_init`, `bsp_millis`, `bsp_delay_ms`, `bsp_delay_us`, `bsp_iwdg_init`, `bsp_iwdg_kick`, `bsp_force_outputs_safe` |
| `io` | `io_power_en`, `io_relay`, `io_fan`, `io_led`, `io_led_toggle`, `io_buzz`, `io_reset_c_err`, `io_opto_fb_raw`, `io_1cf_raw`, `io_err_current_raw`, `io_inverter_allowed`, `io_mains_raw` |
| `pwm_pushpull` | `pwm_pp_init`, `pwm_pp_start`, `pwm_pp_stop`, `pwm_pp_emergency_off` (ISR-safe), `pwm_pp_set_duty_q15`, `pwm_pp_get_duty_q15`, `pwm_pp_is_running` |
| `spwm` | `spwm_init`, `spwm_start`, `spwm_stop`, `spwm_emergency_off`, `spwm_set_amplitude_q15`, `spwm_get_amplitude_q15`, `spwm_index`, `spwm_is_running`, `spwm_on_update_isr` |
| `unfolder` | `unfolder_init`, `unfolder_start`, `unfolder_stop`, `unfolder_emergency_off`, `unfolder_update_from_index`, `unfolder_is_running` |
| `adc_dma` | `adc_dma_init`, `adc_dma_start`, `adc_raw` |
| `measure` | `measure_init`, `measure_tick_1ms`, `measure_vbat_mv`, `measure_vbus_mv`, `measure_iout_ma`, `measure_ntc_raw` |
| `control` | `control_init`, `control_reset_and_softstart`, `control_freeze`, `control_tick_1ms(inverter_running)` |
| `protect` | `protect_init`, `protect_on_err_current_isr`, `protect_tick_1ms(inverter_should_run)`, `protect_fault`, `protect_fault_name`, `protect_is_latched` (**means lockout**), `protect_is_pending_retry`, `protect_retry_count`, `protect_try_clear_for_retry`, `protect_pulse_reset_latch`, `protect_clear_on_line`, `protect_inputs_ok_for_start` |
| `line` | `line_init`, `line_tick_1ms`, `line_mains_present` |
| `state_machine` | `sm_init`, `sm_tick_1ms`, `sm_state`, `sm_state_name` |
| `uart_tx` | `uart_init`, `uart_write`, `uart_write_u32`, `uart_write_crlf`, `uart_telemetry_tick_1ms`, `uart_on_txe_isr` |

Comments in the C sources are English.

---

## 6. Control flow

### 6.1 Boot order (`main`)

1. `bsp_gpio_init` — **first**, still on HSI. All power-stage pins
   push-pull **LOW**; `POWER_EN` asserted; ADC pins analog; NC stubs
   analog; PA13/PA14 untouched.
2. `bsp_clock_init` — 1 wait state + prefetch, then 48 MHz PLL.
3. `bsp_systick_init`.
4. `modules_init`: `io`, `uart`, `pwm_pp`, `spwm`, `unfolder`,
   `adc_dma_init`, `measure`, `control`, `protect`, `line`, `sm`,
   then `adc_dma_start`. PWM modules configure timers but leave pins
   as GPIO low; AF is applied only in `*_start`.
5. `bsp_iwdg_init` last, so PLL/ADC calib cannot trip the watchdog.

### 6.2 Main loop

Every 1 ms (`bsp_millis` change, catch-up with `last_ms++`):

`measure_tick_1ms` → `line_tick_1ms` → `sm_tick_1ms` (this calls
`protect_tick_1ms` and, in SOFTSTART/BACKUP, `control_tick_1ms(true)`)
→ `uart_telemetry_tick_1ms` → `bsp_iwdg_kick`. Otherwise `__WFI()`.

If `TEST_PWM_ONLY` is 1, the state machine is **not** ticked; see §7.

### 6.3 Interrupts (priority 0 = highest; Cortex-M0: 0..3)

| IRQ | Handler | Prio | Role |
|---|---|---|---|
| EXTI4_15 | clear EXTI5, then `protect_on_err_current_isr` | 0 | Kill PWM_SINE, unfolder, push-pull, relay; set `s_oc_irq` only |
| TIM14 | `spwm_on_update_isr` | 1 | Advance LUT, write next CCR, `unfolder_update_from_index` |
| DMA1 Ch1 / ADC | empty / unused TC | 2 | Configured; circular DMA does not need the ISR |
| SysTick | `bsp_systick_tick` | 3 | `s_millis++` |
| USART1 TXE | `uart_on_txe_isr` | 3 | One TX byte |

`NMI_Handler` / `HardFault_Handler` call `bsp_force_outputs_safe`
(GPIO-low on PWM_SINE / PWM_A=PA7 / PWM_B / RLY / unfolder; TIM1 MOE
off; TIM3 **CC2E** off; `POWER_EN` left on) then spin until IWDG resets.

Keep ISRs short. Never call `bsp_delay_us` / latch-reset from EXTI.
Budget: TIM14 must finish well under 25 µs (typically << 5 µs).

### 6.4 State machine

```mermaid
stateDiagram-v2
  [*] --> ST_INIT: sm_init
  ST_INIT --> ST_LINE: 50 ms AND mains
  ST_INIT --> ST_SOFTSTART: 50 ms AND not mains AND 1CF AND inputs OK
  ST_INIT --> ST_STANDBY: 50 ms otherwise
  ST_LINE --> ST_SOFTSTART: mains lost AND 1CF AND inputs OK
  ST_LINE --> ST_STANDBY: mains lost otherwise
  ST_STANDBY --> ST_LINE: mains present
  ST_STANDBY --> ST_SOFTSTART: 1CF AND inputs OK
  ST_SOFTSTART --> ST_LINE: mains returns
  ST_SOFTSTART --> ST_STANDBY: 1CF drops
  ST_SOFTSTART --> ST_BACKUP: SPWM on AND t >= 420 ms
  ST_SOFTSTART --> ST_FAULT: new fault
  ST_BACKUP --> ST_LINE: mains returns
  ST_BACKUP --> ST_STANDBY: 1CF drops
  ST_BACKUP --> ST_FAULT: new fault
  ST_FAULT --> ST_LINE: mains present
  ST_FAULT --> ST_SOFTSTART: retry clear AND 1CF AND inputs OK
  ST_FAULT --> ST_LOCKOUT: protect_is_latched
  ST_LOCKOUT --> ST_LINE: mains present
```

`protect_tick_1ms` runs at the **start** of every `sm_tick_1ms`. Software
trips (OV/UV/OT/battery/firmware OC) run only when the state is
SOFTSTART or BACKUP. A new fault → `go_fault()` (or `ST_LOCKOUT` if
already locked). `ERR_CURRENT` EXTI can fire in any state.

Entry actions (see `go_*` in `state_machine.c`):

- **LINE:** all power stage off, `control_freeze`, `protect_clear_on_line`
  (clears retry **and lockout**, pulses latch reset). `POWER_EN` stays on.
- **STANDBY:** power stage off, `POWER_EN` on.
- **SOFTSTART:** off, then `control_reset_and_softstart` (vref and
  integral from **0**), `pwm_pp_start` at duty 0. SPWM still off.
- SPWM + unfolder start when `vbus >= VBUS_REF_MV - 25000` (295 V) and
  `s_state_ms >= 80`. Relay and `ST_BACKUP` when
  `s_state_ms >= PUSHPULL_SOFTSTART_MS + LINE_TRANSFER_DELAY_MS` (400+20
  = 420 ms).
- **FAULT / LOCKOUT:** power stage off. Retry after
  `PROTECT_RETRY_DELAY_MS` (1500 ms) via `protect_try_clear_for_retry`.
  Lockout leaves only on mains → LINE or a hardware reset.

LED: LINE 1 s toggle, STANDBY 2 s, SOFTSTART 400 ms, BACKUP 200 ms,
FAULT 80 ms, LOCKOUT solid on. Fan is **NTC-only** (`NTC_FAN_ON_ADC =
1600` on, `1800` off), not forced in BACKUP.

### 6.5 Bus PI and SPWM amplitude (`control.c`)

Units: voltages in **millivolts**, duty/amplitude in **Q15** (32768 = 1.0).
Gains are **Q8** (`/ 256`). The integrator `s_integ` is stored as
`duty_q15 × 256`.

```
err = vref_mv - vbus_mv
s_integ += VBUS_KI_Q8 * err          /* Ki=8, clamp [0, DUTY_MAX*256] */
duty = (VBUS_KP_Q8 * err) / 256 + s_integ / 256
duty clamped to [0, PUSHPULL_DUTY_MAX_Q15]
```

`VBUS_REF_MV = 320000`, ramped at `VBUS_SOFTSTART_MV_PER_MS = 800`
(0 → 320 V in 400 ms). No AC voltage feedback.

SPWM amplitude (only if `vbus >= VBUS_FF_MIN_MV` = 200 V):

```
amp = SPWM_DUTY_MAX_Q15 * (VBUS_FF_NOM_MV/100) / (vbus/100)
```

At 320 V this is the 0.95 cap. Load current does not reduce amplitude.
Amp forced to 0 only if `vbus < VBUS_REF_MV/2`. A sag of more than
20 V below Vref (typical when the battery is near 11 V and the
push-pull is at the duty cap) must not chop the sine; feed-forward
keeps modulating from the measured bus. Software overcurrent is a
trip in `protect.c` when filtered `iout > IOUT_OC_MA` (1600 mA).

### 6.6 SPWM / unfolder sync

Each TIM14 update: increment index (mod 800), load CCR for the **next**
period, then update unfolder GPIO for the **current** index. Both-off
windows (~300 µs) cover the two zero crossings. If AC polarity is
wrong on the bench, set `UNFOLDER_A_IS_POSITIVE` to 0.

### 6.7 Protections

**Fast path (`protect_on_err_current_isr`):** GPIO-low `spwm` (PA4),
unfolder, `pwm_pp` (PA7 and PA8), `io_relay(false)`, `s_oc_irq = true`.
No delay, no latch-reset, no retry math in the ISR. `protect_tick_1ms`
then `declare_fault(FAULT_OVERCURRENT)`.

**Software trips** (inverter running only), in code order: OT (`ntc <=
800`), VBAT_OV (≥15.0 V), VBAT_UV (<10.5 V), VBUS_OV (≥360 V), VBUS_UV
(after the bus has reached 280 V = `VBUS_UV_RUN_MV+30000`, then drop
below 250 V), firmware OC (`iout > 1600 mA`).

**Retry:** three faults inside a 30 s window → `FAULT_LOCKOUT`. On a
non-lockout fault the latch is pulsed immediately (200 µs on
`RESET_C_ERR`). `protect_is_latched()` returns **only** the lockout
flag.

Telemetry line every 200 ms:

```
t=<ms> st=<INIT|LINE|...> fault=<NONE|OC|VBUS_OV|...> vbat=<mV> vbus=<mV>
iout=<mA> ntc=<raw> duty=<q15> amp=<q15> retry=<n> mains=<0|1> cf=<0|1>
```

---

## 7. `config.h` tunables and `TEST_PWM_ONLY`

All knobs live in `Inc/config.h`. Important groups:

| Macro | Default | Notes |
|---|---|---|
| `PUSHPULL_FREQ_HZ` / `PUSHPULL_ARR` | 25000 / formula | ARR must stay `SYSCLK/F−1`. Recompute duty cap so both-off ≥ ~1 µs |
| `PUSHPULL_DUTY_MAX_Q15` | 15400 | Do not exceed ~0.48 |
| `SPWM_FREQ_HZ` / `MAINS_FREQ_HZ` | 40000 / 50 | Samples = 800; rebuild LUT if this changes |
| `SPWM_DUTY_MAX_Q15` | 31129 | Keep below 1.0 for IR2104 bootstrap |
| `UNFOLDER_DEADTIME_SAMPLES` | 12 | 300 µs at 40 kHz |
| `VBUS_REF_MV`, `VBUS_KP_Q8`, `VBUS_KI_Q8` | 320000, 40, 8 | Bench-tune; integral scale is ×256 |
| `IOUT_OC_MA` | 1600 | Software OC trip; wrong if C_FB gain ≠ 1 — fix `IOUT_NUM`/`DEN` first |
| `VBAT_*`, `VBUS_OV_MV`, `VBUS_UV_RUN_MV` | 10.5 / 11.5 / 15 V; 360 V; 250 V | UV arm at 280 V in code |
| `NTC_TRIP_ADC` / `NTC_RECOVER_ADC` | 800 / 1000 | B=3950 assumed; calibrate |
| `PROTECT_RETRY_*`, `PROTECT_LATCH_RESET_US` | 3 / 30 s / 1500 ms / 200 µs | |
| `LINE_LOSS_TIMEOUT_MS` | 30 | Half-cycle OPTO_FB: mains lost after this long with no pulse |
| `POWER_EN_ACTIVE_HIGH`, `OPTO_FB_HIGH_MEANS_MAINS`, `CF1_HIGH_ALLOWS_INVERTER` | 1 | Assumptions; invert if the bench disagrees |
| `RLY_C_ACTIVE_HIGH`, `RESET_C_ERR_ACTIVE_HIGH` | 1 | Confirmed |
| `PWM_*_OUTPUT_POLARITY_INVERT` | 0 | Scope GA/GB before transformer power |
| `BUZZ_ENABLED` | 0 | Pin is PA6; leave 0 until you want beeps |

### `TEST_PWM_ONLY`

Set `#define TEST_PWM_ONLY 1` in `config.h` (or pass `-DTEST_PWM_ONLY=1`
on the compiler command line), rebuild, and flash.

- After normal init (GPIO safe, clocks, modules, IWDG), firmware
  starts **only** the push-pull at a fixed duty
  `TEST_PWM_DUTY_Q15` (default 6554 ≈ 20%).
- Relay, unfolder, SPWM and the state machine stay off.
- UART prints `TEST_PWM_ONLY PA7/PA8 25kHz 180deg duty=...` and still
  emits telemetry; IWDG is kicked.
- Use on a current-limited bench **without** the transformers (or with
  gates isolated) to verify 25 kHz, 180°, both-off gap on **PA7 vs PA8**
  and then GA vs GB.
- Set it back to **0** for normal UPS operation.

---

## 8. Hardware facts and known limitations

- **No AC output voltage feedback.** RMS is feed-forward from Vbus only.
- **DcToSin IR2104 `/SD` is tied to +5G.** Firmware must drive `PWM_SINE`
  (PA4) low on a fault; disabling the timer first would leave the pin
  Hi-Z (OSSI=0). Always GPIO-low, then disable the timer.
- **Q5–Q8 are IRF1404 (40 V)** on the assembled schematic — a hardware
  risk, not something firmware can fix.
- **DK912 charger** is not MCU-controlled; its schematic pinout is
  still wrong.
- **1CF** is a 24 V *external* input (not a pull-up net). HIGH is
  assumed “allow backup inverter.”
- **RLY_C** and **RESET_C_ERR** are active HIGH (confirmed).
- **POWER_EN** is assumed active HIGH and is held on in LINE and in
  `bsp_force_outputs_safe`. If the 3.3 V rail dies in LINE, invert
  `POWER_EN_ACTIVE_HIGH`.
- **C_FB gain = 1** is assumed (0.1 Ω → ADC). If there is an un-noted
  amplifier, `IOUT_NUM` and all current limits are wrong.
- **OPTO_FB** polarity and unfolder polarity must be confirmed on the
  bench (`OPTO_FB_HIGH_MEANS_MAINS`, `UNFOLDER_A_IS_POSITIVE`).
- PI, NTC (B=3950 assumed), the 1.6 A software OC trip and the 320 V
  target are starting points — tune under load.
- Do not add mains-parallel / PLL behaviour without adding AC
  voltage/phase sensing hardware.
- USART is TX-only; there is no free USART1_RX pin without a board change.
- ADC is continuous, not phase-locked to the 40 kHz carrier.

---

## 9. Invariants — follow these when changing code

1. **Never allow both push-pull gates on at once.** Duty cap and the 180°
   CNT offset exist to keep a both-off gap. Do not “just raise duty.”
2. **Always start and stop TIM1 and TIM3 together** through
   `pwm_pp_start` / `pwm_pp_stop` / `pwm_pp_emergency_off`. Do not poke
   one timer’s `CEN` or `CCxE` alone. PWM_A is **TIM3_CH2** (CC2E), not
   CH1.
3. **Safe GPIO before clocks.** New outputs that can drive a gate or
   relay must be initialized low in `bsp_gpio_init` before
   `bsp_clock_init`.
4. **Fault-path order:** GPIO low on PA4 / PA7 / PA8 / unfolder / relay
   **first**, then clear MOE / CCxE / CEN. Same rule in
   `bsp_force_outputs_safe` (HardFault). Do not clear MOE while the pin
   is still in AF (Hi-Z).
5. **Keep ISRs short.** No `bsp_delay_us`, no latch-reset, no UART
   formatting, no PI, in EXTI or TIM14. TIM14 already calls the
   unfolder; do not add heavy work there.
6. **No HAL, no RTOS.** CMSIS + LL only. Keep code portable between
   GCC and ARM Compiler 6 (no GCC-only constructs in shared sources;
   `syscalls.c` is already guarded).
7. **Units:** millivolts / milliamps in the 1 ms loop; Q15 for duty and
   SPWM amplitude; Q8 for PI gains; integrator is `duty_q15 × 256`.
8. **F0 ADC scan order is by channel number**, not the order you write
   the bitmask. If you add a channel, fix `s_raw[]` and `ADC_IDX_*`
   together.
9. **Do not reassign SWD pins** or put a second function on PWM_A
   (PA7) / PWM_B (PA8) / PWM_SINE (PA4).
10. **LINE means all power-stage outputs off**, `POWER_EN` still on, no
    paralleling with mains.
11. After changing pins, update `bsp_force_outputs_safe` bit masks
    (they are raw register writes, not the `PIN_*` macros) and the
    TIM3 channel enable (CC2E).
12. **`LL_GPIO_SetPin*` / `SetAFPin*` take a single pin, never an OR-ed
    mask.** `SetPinMode`, `SetPinSpeed`, `SetPinPull`, `SetAFPin_0_7`
    and `SetAFPin_8_15` square the pin mask, so `PIN_a | PIN_b` writes
    the wrong MODER / OSPEEDR / PUPDR / AFR fields (this is what drove
    PA5 / BATT_FB as SPI1_SCK). `pin_analog()` loops one pin at a time.
    `SetPinOutputType` is the exception that accepts a mask; still pass
    one pin. `BRR` / `BSRR` bit masks are fine.

---

## 10. Build, flash, and bench bring-up

### GCC

```bash
cd firmware
make            # arm-none-eabi-gcc
# outputs: build/ups_firmware.elf .hex .bin
```

Defines: `STM32F030x6`, `USE_FULL_LL_DRIVER`. To enable the PWM bench
mode without editing the header: add `-DTEST_PWM_ONLY=1` to the
compiler flags and rebuild.

### Keil uVision 5

Open `MDK-ARM/UPS_Firmware.uvprojx`. Pack `Keil::STM32F0xx_DFP`,
compiler ARM Compiler 6, defines as above, flash algorithm
`STM32F0xx_32.FLM`, debugger ST-Link. Output
`MDK-ARM/Objects/ups_firmware.hex`. Do not add `syscalls.c` to the
Keil project. `TEST_PWM_ONLY` is in `config.h` (or add the define in
the target options).

### Bench order

1. **Control rail only**, transformers disconnected or gates isolated,
   current-limited 3.3 V / logic supply. SWD program. Expect the UART
   banner and 200 ms telemetry on PB6 (115200 8N1).
2. With `1CF` low, confirm PA7, PA8, PA4, PB3, PB4, PA12 stay low.
   Check `vbat` / `ntc` / `mains` / `cf` against a meter and the real
   inputs; fix polarity macros if they are inverted **before** applying
   power-stage voltage.
3. Enable `TEST_PWM_ONLY`, reflash, **scope PA7 vs PA8**: 25 kHz, 180°,
   ~20% duty, both-off ~1.2 µs, **no overlap**. Then scope GA vs GB
   (after T3 / EG2131). If a phase is inverted, use the polarity
   macros — do not swap duty logic casually.
4. Set `TEST_PWM_ONLY` back to 0. Still without the transformer (or
   still current-limited), allow a SOFTSTART/BACKUP (1CF high, mains
   lost) and scope PWM_SINE (40 kHz sine envelope) and the unfolder
   both-off around zero.
5. Deliberately raise `ERR_CURRENT` (or the latch): all PWMs must fall
   immediately; a ~200 µs pulse should appear on PB7.
6. Only then connect the transformers, still current-limited, no load.
   `vbus` should climb toward 320000 mV without hitting 360 V. Then
   add load and tune PI / OC trip / NTC.

Three faults in 30 s → `LOCKOUT` (LED solid). Mains returning to LINE,
or NRST, clears it.

---

*End of project context. Prefer `Inc/config.h` and the sources above
over any older review or plan document.*
