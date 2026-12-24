# UPS firmware — STM32F030K6T6

CMSIS + STM32F0 LL (no HAL, no RTOS). Toolchain: `arm-none-eabi-gcc`.

```
make            # build/ups_firmware.elf + .bin + .hex, prints size
make clean
```

Flash with any SWD probe, for example:

```
openocd -f interface/stlink.cfg -f target/stm32f0x.cfg \
  -c "program build/ups_firmware.elf verify reset exit"
```

UART telemetry is 115200 8N1 on **PB6** (USART1_TX). There is no RX.

## Architecture (short)

- Push-pull: TIM1_CH1 (PA8 = PWM_B) master + TIM3_CH1 (PA6 = PWM_A) slave,
  25 kHz, 180° phase shift, duty clamped at 0.47 (≈ 1.2 µs both-off).
- SPWM: TIM14_CH1 (PA4 = PWM_SINE), 40 kHz, 800-sample 50 Hz LUT.
- Unfolder: PB4 / PB3 GPIO, both-off ≈ 300 µs at each zero crossing.
- ERR_CURRENT (PB5, EXTI rising, prio 0) immediately forces PWM_SINE low
  (the DcToSin IR2104 /SD is tied to +5G, so firmware is the only cut-off).
- LINE (mains present): every power-stage output is off/safe. POWER_EN stays
  asserted so the 12 V / 3.3 V rail does not collapse. The MCU only monitors
  mains loss, 1CF, battery and NTC.
- 1CF (PA11): 24 V input, HIGH allows backup inverter, LOW keeps STANDBY.

All pins, polarities and tunables live in `Inc/config.h`.

## Things that MUST be verified on the bench

1. **PA6 is PWM_A**, not the buzzer. The Control-sheet schematic labels the
   same pin-12 wire “BUZZ” near the MCU and “PWM_A” at the port. Do **not**
   enable `BUZZ_ENABLED` until continuity is checked. PA15 is an unverified
   candidate (unlabeled wire) and is held low.
2. **Gate polarity / dead-time.** PWM_B goes to HIN, PWM_A goes through T3
   to LIN. Scope GA vs GB on the EG2131 outputs *before* the transformers
   are connected. If a half is inverted, set `PWM_A_OUTPUT_POLARITY_INVERT`
   or `PWM_B_OUTPUT_POLARITY_INVERT` in `config.h`.
3. **OPTO_FB polarity.** Firmware assumes HIGH = mains present. Invert
   `OPTO_FB_HIGH_MEANS_MAINS` if the opto is wired the other way.
4. **1CF semantics.** Firmware assumes HIGH (24 V present) = allow inverter.
5. **POWER_EN** is assumed active-HIGH and is kept ON in LINE. Confirm EN1/EN2
   vs POWER_EN on the PowerLowVoltage sheet.
6. **RLY_C** and **RESET_C_ERR** are active-HIGH (confirmed).
7. **Unfolder polarity.** Swap `UNFOLDER_A_IS_POSITIVE` if the AC output is
   inverted (no closed-loop Vout sense on this board).
8. PI gains, NTC thresholds (B=3950 assumed), current foldback and Vbus
   reference (320 V) are starting points — tune under load.

## First power-up procedure

1. No load on the AC output. Disconnect / lift the push-pull transformers
   (or at least do not apply battery to the power stage) until step 6.
2. Confirm PA6 ↔ PWM_A continuity and that the buzzer is *not* on PA6.
   Identify the real BUZZ net (possibly PA15).
3. Program via SWD (PA13/PA14). Do not leave SWD pins reconfigured.
4. Power the control rail only (3.3 V / 12 V logic) from a current-limited
   supply. Check 3.3 V, NRST, and the UART banner + 200 ms telemetry.
5. Hold **1CF low** so the inverter cannot start (`st=LINE` or `STANDBY`).
   Confirm PWM_A, PWM_B, PWM_SINE, H-BRIDGE-A/B and RLY_C stay low.
6. Still with transformers disconnected (or gates isolated), force a backup
   attempt (1CF high, OPTO_FB = mains lost) and **scope PWM_A vs PWM_B**
   and then **GA vs GB**: 25 kHz, 180°, both-off ≥ 0.8 µs, never overlapping
   on-times. Scope PWM_SINE at 40 kHz and the unfolder dead-time around
   zero crossings.
7. Only then connect the transformers, still current-limited, no load.
   Watch `vbus=` climb toward 320 V during SOFTSTART. If it runs away or
   ERRs, the latch + EXTI path must cut PWM_SINE immediately — confirm
   that with a deliberate short-circuit only after the rest is trusted.
8. Add load gradually. Tune Kp/Ki, foldback and NTC thresholds.

A hardware reset (or mains returning to LINE) clears a retry window;
three faults in 30 s go to LOCKOUT until mains returns or a reset.


## Keil MDK (uVision 5)

The same sources also build with **ARM Compiler 6 (armclang)** via the
uVision project in `MDK-ARM/`:

1. Install **Keil MDK-ARM v5** (the free ST / Cortex-M0 edition is enough).
2. In Pack Installer, install **`Keil::STM32F0xx_DFP`**. Version **2.1.1** is
   the one referenced by the project (device, SVD, flash algorithm). A newer
   3.x pack also provides the device; startup and CMSIS/LL sources are already
   in this tree, so uVision does not need the pack for compilation.
3. Open `MDK-ARM/UPS_Firmware.uvprojx`.
4. Target: **STM32F030K6Tx**, compiler **ARMCLANG (AC6)**, debugger **ST-Link**
   (SWD). Hex output is enabled (`MDK-ARM/Objects/ups_firmware.hex`).
5. Build (F7), then Download / Debug.

Stack is 512 bytes and heap is 0, matching the GCC linker script. Microlib is
on. Groups: App, Drivers/LL, CMSIS, Startup (`startup_stm32f030x6.s` in ARM
assembler syntax). `Src/syscalls.c` is GCC-only and is not in the uVision
project.

Defines: `STM32F030x6`, `USE_FULL_LL_DRIVER`.
