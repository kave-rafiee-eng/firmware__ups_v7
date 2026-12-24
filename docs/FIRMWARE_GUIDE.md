# راهنمای فرمور UPS — STM32F030K6T6

**مخاطب:** کاوه، ادامه‌دهندهٔ همین کد در Keil MDK (و در صورت نیاز Makefile گنو).  
**وضعیت سند:** منطبق بر کد **پس از ممیزی ۱ دسامبر ۲۰۲۶** (`REVIEW.md`). فقط همان چیزی که الان در درخت `/workspace/ups/firmware` هست توصیف شده، نه طرح‌های قبلی و نه قابلیت‌هایی که «خوب است داشته باشیم».  
**قرارداد نگارش:** توضیح‌ها فارسی‌اند؛ نام فایل، تابع، رجیستر، ماکرو و شناسهٔ C عیناً انگلیسی مانده‌اند.

اگر یک فرض سخت‌افزاری در `Inc/config.h` با برچسب ASSUMPTION یا UNVERIFIED آمده، در این راهنما هم همان‌طور مشخص شده است. قبل از اعمال توان به طبقهٔ قدرت آن‌ها را روی برد تأیید کنید.

---

## ۱) نمای کلی و نقشهٔ سخت‌افزار به فرمور

این فرمور کنترل یک UPS آفلاین حدود ۳۰۰ وات است: باتری ۱۲ ولت سرب‌اسیدی، مبدل پوش‌پول ۱۲ به حدود ۳۲۰ ولت، باک SPWM و پل آنفولدر ۵۰ هرتز، رلهٔ انتقال بار، و شارژر مستقل DK912 که نرم‌افزار آن را کنترل نمی‌کند.

MCU همان `STM32F030K6T6` (LQFP32، ۳۲ کیلوبایت Flash، ۴ کیلوبایت SRAM) است. نرم‌افزار **CMSIS + STM32F0 LL** است، **بدون HAL و بدون RTOS**. حلقهٔ اصلی در `main` با تیک ۱ میلی‌ثانیه کار می‌کند؛ کارهای زمان‌بحرانی در وقفه انجام می‌شوند.

نقش MCU در دو حالت خلاصه می‌شود:

- **LINE** (برق شهر حاضر): همهٔ خروجی‌های طبقهٔ قدرت خاموش/ایمن می‌مانند. فقط مانیتور (`OPTO_FB`، `1CF`، باتری، NTC) و زنده نگه‌داشتن ریل با `POWER_EN`. اینورتر هرگز با برق شهر موازی نمی‌شود (فیدبک ولتاژ AC و PLL در سخت‌افزار وجود ندارد).
- **BACKUP** (قطع برق و اجازهٔ `1CF`): پوش‌پول باس را با حلقهٔ PI به حدود ۳۲۰ ولت می‌رساند، SPWM سینوس را می‌سازد، آنفولدر نیم‌سیکل را عوض می‌کند، و رله بار را به خروجی اینورتر می‌دهد.

```mermaid
flowchart TB
  subgraph ISRs
    EXTI["EXTI4_15  prio 0"]
    TIM14ISR["TIM14_IRQ  prio 1"]
    USARTISR["USART1_IRQ  prio 3"]
    SYSTICK["SysTick  prio 3"]
  end

  subgraph MAIN["1 ms loop in main"]
    direction TB
    MEAS[measure] --> LINE[line] --> SM[state_machine]
    SM --> CTRL[control]
    UART[uart_tx]
    IWDG[IWDG kick]
  end

  subgraph PWR["Power stage"]
    PP["pwm_pushpull\nTIM1+TIM3"]
    SPWM["spwm  TIM14"]
    UNF["unfolder  GPIO"]
    RLY["io: relay / fan / POWER_EN"]
  end

  ADC[adc_dma] --> MEAS
  EXTI --> PROT[protect]
  PROT --> SPWM
  PROT --> UNF
  PROT --> PP
  PROT --> RLY
  TIM14ISR --> SPWM
  SPWM --> UNF
  SYSTICK --> MAIN
  USARTISR --> UART
  SM --> PP
  SM --> SPWM
  SM --> UNF
  SM --> RLY
  SM --> PROT
  CTRL --> PP
  CTRL --> SPWM
  MEAS --> CTRL
  MEAS --> PROT
  MEAS --> SM
  LINE --> SM
```

### ۱.۱ جدول پایه‌ها (LQFP32)

منبع: شیت Control شماتیک مونتاژشده + `Inc/config.h`. شمارهٔ AF از جدول ۱۲ و ۱۳ دیتاشیت DS9773 تأیید شده است.

| پین | MCU | نت | جهت | Peripheral / AF | معنی در فرمور |
|---:|---|---|---|---|---|
| 1 | VDD | +3.3 | تغذیه | — | |
| 2 | PF0 | NC | — | Analog | در `bsp_gpio_init` آنالوگ، شناور نماند |
| 3 | PF1 | NC | — | Analog | همین |
| 4 | NRST | NRST | I | Reset | سخت‌افزاری |
| 5 | VDDA | +3.3 | تغذیه ADC | — | |
| 6 | PA0 | C_FB (=OUT_CURRENT) | I | ADC_IN0 | جریان خروجی، شنت ۰.۱ اهم |
| 7 | PA1 | NTC | I | ADC_IN1 | دما؛ ADC کمتر = گرم‌تر |
| 8 | PA2 | سیم کوتاه / بدون برچسب | — | Analog | NC فرض شده |
| 9 | PA3 | DCBUS_VFB | I | ADC_IN3 | فیدبک باس؛ تقسیم ۲×۲۷۰k / ۲.۲k |
| 10 | PA4 | PWM_SINE | O | TIM14_CH1 **AF4** | حامل SPWM ۴۰ کیلوهرتز |
| 11 | PA5 | BATT_FB | I | ADC_IN5 | ولتاژ باتری؛ ۴۷k / ۲.۲k |
| 12 | PA6 | PWM_A | O | TIM3_CH1 **AF1** | یک فاز پوش‌پول. روی شماتیک نزدیک MCU برچسب BUZZ هم دارد — بازر را روی این پایه راه نیندازید |
| 13 | PA7 | FAN | O | GPIO | فن. این پایه TIM1_CH1N است؛ مکمل سخت‌افزاری TIM1 در دسترس نیست |
| 14 | PB0 | POWER_EN | O | GPIO | فرض: اکتیو-های، مبدل‌ها / مسیر Q9 را روشن می‌کند؛ در LINE روشن می‌ماند |
| 15 | PB1 | استاب کوتاه | — | Analog | NC فرض شده |
| 16 | VSS | GND | تغذیه | — | |
| 17 | VDD | +3.3 | تغذیه | — | |
| 18 | PA8 | PWM_B | O | TIM1_CH1 **AF2** | فاز دیگر پوش‌پول (به HIN) |
| 19 | PA9 | LED | O | GPIO | وضعیت؛ اکتیو-های |
| 20 | PA10 | OPTO_FB | I | GPIO | حضور برق شهر. فرض: های = برق هست. بدون پول داخلی |
| 21 | PA11 | 1CF | I | GPIO | ورودی ۲۴ ولت خارجی. های = اجازهٔ اینورتر بک‌آپ |
| 22 | PA12 | RLY_C | O | GPIO | فرمان رلهٔ انتقال؛ اکتیو-های (تأیید شده) |
| 23 | PA13 | SWDIO | I/O | SWD | دست نخورده |
| 24 | PA14 | SWCLK | I | SWD | دست نخورده |
| 25 | PA15 | سیم بدون برچسب | ؟ | GPIO | کاندید تأییدنشده برای BUZZ؛ `BUZZ_ENABLED=0` و پایه LOW نگه داشته می‌شود |
| 26 | PB3 | H-BRIDGE-B | O | GPIO | آنفولدر، از طریق اپتو + IR2104 |
| 27 | PB4 | H-BRIDGE-A | O | GPIO | آنفولدر |
| 28 | PB5 | ERR_CURRENT | I | EXTI5 rising | خطای جریان لاتچ‌شده؛ اکتیو-های |
| 29 | PB6 | TX | O | USART1_TX **AF0** | تله‌متری ۱۱۵۲۰۰ ۸N1، فقط TX |
| 30 | PB7 | RESET_C_ERR | O | GPIO | ریست لاتچ ۷۴HC74 از طریق OP4؛ اکتیو-های |
| 31 | BOOT0 | GND | I | Boot | سخت به زمین؛ اجرا از Flash |
| 32 | VSS | GND | تغذیه | — | |

برنامه‌ریزی فقط از SWD است (BOOT0 به زمین سخت شده). RX برای USART1 روی برد به MCU وصل نیست (PB7 همان RESET است).

---

## ۲) ساختار پروژه و مسئولیت هر ماژول

### ۲.۱ درخت فایل

```
firmware/
  Inc/          هدرهای برنامه و config.h
  Src/          پیاده‌سازی C
  startup/startup_stm32f030x6.s     استارتاپ گنو (سینتکس GCC)
  MDK-ARM/startup_stm32f030x6.s     استارتاپ Keil (سینتکس ARM assembler)
  MDK-ARM/UPS_Firmware.uvprojx      پروژهٔ uVision 5، ARM Compiler 6
  linker/STM32F030K6TX_FLASH.ld     لینکر گنو: Flash 32K @ 0x08000000، RAM 4K @ 0x20000000، استک 0x200، هیپ 0
  Drivers/      CMSIS + هدر/سورس LL (بدون HAL)
  Makefile      arm-none-eabi-gcc
  docs/         همین راهنما و REVIEW.md در ریشهٔ firmware
```

در Keil گروه‌ها عبارتند از: `App` (همهٔ `Src/*.c` به‌جز `syscalls.c`)، `Drivers/LL`، `CMSIS` (`system_stm32f0xx.c`)، `Startup`. فایل `syscalls.c` فقط برای لینک newlib در گنو است (`_init` / `_fini`) و با شرط `__GNUC__ && !__ARMCC_VERSION` خالی می‌ماند.

استک در هر دو ابزار **۵۱۲ بایت** و هیپ **صفر** است. در Keil microlib روشن است.

### ۲.۲ ماژول‌ها و API عمومی

| ماژول | فایل‌ها | مسئولیت | توابع عمومی |
|---|---|---|---|
| config | `Inc/config.h` | تنها منبع پایه‌ها، قطبیت و همهٔ tunables | ماکروها |
| bsp | `bsp.h/.c` | کلاک، GPIO اولیه، SysTick، تأخیر، IWDG، قطع اضطراری خام رجیستری | `bsp_gpio_init`, `bsp_clock_init`, `bsp_systick_init`, `bsp_millis`, `bsp_delay_ms`, `bsp_delay_us`, `bsp_systick_tick`, `bsp_iwdg_init`, `bsp_iwdg_kick`, `bsp_force_outputs_safe` |
| io | `io.h/.c` | نوشتن/خواندن GPIO منطقی با در نظر گرفتن اکتیو-های/لو | `io_init`, `io_power_en`, `io_relay`, `io_fan`, `io_led`, `io_led_toggle`, `io_buzz`, `io_reset_c_err`, `io_opto_fb_raw`, `io_1cf_raw`, `io_err_current_raw`, `io_inverter_allowed`, `io_mains_raw` |
| pwm_pushpull | `pwm_pushpull.h/.c` | TIM1+TIM3، ۲۵ کیلوهرتز، ۱۸۰ درجه، duty تا ۰.۴۷ | `pwm_pp_init`, `pwm_pp_start`, `pwm_pp_stop`, `pwm_pp_emergency_off`, `pwm_pp_set_duty_q15`, `pwm_pp_get_duty_q15`, `pwm_pp_is_running` |
| spwm | `spwm.h/.c`, `sine_lut.h` | TIM14، ۴۰ کیلوهرتز، LUT ربع‌موج، دامنه Q15 | `spwm_init`, `spwm_start`, `spwm_stop`, `spwm_emergency_off`, `spwm_set_amplitude_q15`, `spwm_get_amplitude_q15`, `spwm_index`, `spwm_is_running`, `spwm_on_update_isr` |
| unfolder | `unfolder.h/.c` | پل ۵۰ هرتز روی PB4/PB3 و پنجرهٔ هر دو خاموش | `unfolder_init`, `unfolder_start`, `unfolder_stop`, `unfolder_emergency_off`, `unfolder_update_from_index`, `unfolder_is_running` |
| adc_dma | `adc_dma.h/.c` | ADC پیوسته + DMA حلقوی، چهار کانال | `adc_dma_init`, `adc_dma_start`, `adc_raw`, `adc_dma_on_tc_isr` |
| measure | `measure.h/.c` | تبدیل raw به میلی‌ولت/میلی‌آمپر و فیلتر IIR در تیک ۱ms | `measure_init`, `measure_tick_1ms`, `measure_vbat_mv`, `measure_vbus_mv`, `measure_iout_ma`, `measure_ntc_raw` |
| control | `control.h/.c` | PI باس، سافت‌استارت مرجع، feedforward دامنه، foldback جریان | `control_init`, `control_reset_and_softstart`, `control_freeze`, `control_tick_1ms(inverter_running)` |
| protect | `protect.h/.c` | EXTI خطا، آستانه‌های نرم‌افزاری، retry/lockout، پالس ریست لاتچ | رجوع به جدول زیر |
| line | `line.h/.c` | debounce سی‌میلی‌ثانیه‌ای `OPTO_FB` | `line_init`, `line_tick_1ms`, `line_mains_present` |
| state_machine | `state_machine.h/.c` | حالت‌ها و انتقال‌ها، LED و فن | `sm_init`, `sm_tick_1ms`, `sm_state`, `sm_state_name` |
| uart_tx | `uart_tx.h/.c` | USART1 فقط TX، بافر حلقوی، خط تله‌متری ۲۰۰ms | `uart_init`, `uart_write`, `uart_write_n`, `uart_write_u32`, `uart_write_crlf`, `uart_telemetry_tick_1ms`, `uart_on_txe_isr` |
| it | `stm32f0xx_it.h/.c` | بدنهٔ وقفه‌ها | handlerهای استاندارد |
| main | `Src/main.c` | ترتیب init و حلقهٔ ۱ms | `main` |

API حفاظت (`protect.h`):

- `protect_init` — EXTI5 روی PB5
- `protect_on_err_current_isr` — مسیر سریع از EXTI
- `protect_tick_1ms(inverter_should_run)` — true اگر همین تیکFAULT جدید اعلام شده
- `protect_fault` / `protect_fault_name` / `protect_is_latched` (فقط همان `s_lockout`) / `protect_is_pending_retry` / `protect_retry_count`
- `protect_try_clear_for_retry` — بعد از تأخیر retry، اگر شرایط سالم باشد
- `protect_pulse_reset_latch` — پالس ۲۰۰µs روی `RESET_C_ERR`
- `protect_clear_on_line` — فراموشی پنجرهٔ retry وقتی برق برمی‌گردد
- `protect_inputs_ok_for_start` — باتری، NTC، لاتچ و lockout اجازهٔ استارت می‌دهند

تشریح دقیق رفتار هر کدام در بخش‌های بعدی آمده است.

---

## ۳) توالی بوت: از `Reset_Handler` تا `main`

دو فایل استارتاپ وجود دارد که نقش یکسانی دارند:

- گنو: `startup/startup_stm32f030x6.s` — کپی `.data`، صفر کردن `.bss`، فراخوانی `SystemInit` سپس `main`.
- Keil: `MDK-ARM/startup_stm32f030x6.s` — `__initial_sp` برابر انتهای استک ۵۱۲ بایتی، `Reset_Handler` ابتدا `SystemInit` را صدا می‌زند و بعد به `__main` کتابخانه می‌رود (که `main` را صدا می‌زند). هیپ صفر است.

`SystemInit` در `Drivers/CMSIS/Device/ST/STM32F0xx/Source/system_stm32f0xx.c` فقط تنظیمات پیش‌فرض بعد از ریست را انجام می‌دهد؛ کلاک ۴۸ مگاهرتز اینجا ساخته نمی‌شود.

سپس `main` در `Src/main.c` با این **ترتیب عمدی** جلو می‌رود:

1. **`bsp_gpio_init`** — هنوز روی HSI حدود ۸ مگاهرتز. همهٔ خروجی‌های طبقهٔ قدرت (PWM_SINE، PWM_A، PWM_B، H-BRIDGE-A/B، RLY_C، RESET_C_ERR، FAN، LED، کاندید BUZZ) push-pull و **LOW** می‌شوند. `POWER_EN` اکتیو می‌شود (فرض اکتیو-های) تا ریل ۱۲/۳.۳ ولت نیفتد. ورودی‌ها بدون پول داخلی. پایه‌های NC آنالوگ. PA13/PA14 دست نخورده.  
   دلیل تقدم: بعد از ریست پایه‌های STM32F0 آنالوگ/Hi-Z هستند. اگر اول PLL قفل شود، در همان چند صد میکروثانیه گیت MOSFET فقط به پول‌دان سخت‌افزاری وابسته است.
2. **`bsp_clock_init`** — Flash ۱ wait-state + prefetch، سپس PLL ۴۸ مگاهرتز (بخش ۴).
3. **`bsp_systick_init`** — SysTick روی ۱ کیلوهرتز، اولویت ۳.
4. **`modules_init`** به این ترتیب: `io_init` (خالی؛ کار در GPIO انجام شده)، `uart_init`، `pwm_pp_init`، `spwm_init`، `unfolder_init`، `adc_dma_init`، `measure_init`، `control_init`، `protect_init`، `line_init`، `sm_init`، در آخر `adc_dma_start`.  
   ماژول‌های PWM در init تایمر را پیکربندی می‌کنند اما پایه‌ها را **GPIO پایین** نگه می‌دارند؛ AF فقط در `*_start` اعمال می‌شود.
5. **`bsp_iwdg_init`** — بعد از آنکه init تمام شد، تا حین کالیبراسیون ADC یا قفل PLL ریست نشود.

حلقهٔ بی‌نهایت:

```c
for (;;) {
    uint32_t now = bsp_millis();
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
```

تابع `control_tick_1ms(true)` مستقیماً از `main` صدا زده نمی‌شود؛ فقط از داخل `sm_tick_1ms` وقتی حالت `ST_SOFTSTART` یا `ST_BACKUP` است.

---

## ۴) درخت کلاک

پیاده‌سازی: `bsp_clock_init` در `Src/bsp.c`.

```
HSI 8 MHz  ──►  /2  ──►  PLL ×12  ──►  SYSCLK = 48 MHz
                                       ├─ AHB  ÷1  = 48 MHz  (CPU, GPIO, DMA, Flash)
                                       └─ APB  ÷1  = 48 MHz  (TIM1, TIM3, TIM14, USART1, ADC bus)
```

جزئیات مطابق کد:

- قبل از بالا بردن کلاک: `LL_FLASH_SetLatency(LL_FLASH_LATENCY_1)`، انتظار تا بیت تثبیت شود، سپس `LL_FLASH_EnablePrefetch()` (طبق DS9773 بالای ۲۴ مگاهرتز: ۱ wait-state و prefetch روشن).
- HSI روشن و trim روی ۱۶ (مقدار پیش‌فرض کارخانه).
- منبع PLL: `LL_RCC_PLLSOURCE_HSI_DIV_2` و `LL_RCC_PLL_MUL_12`. روی F030x6 معمولاً `RCC_PLLSRC_PREDIV1_SUPPORT` تعریف نشده و همان فرم دوآرگومانی استفاده می‌شود.
- پیش‌تقسیم AHB و APB هر دو ۱ هستند. در این حالت کلاک تایمرها برابر همان PCLK یعنی **۴۸ مگاهرتز** است (اگر بعدها APB را ÷۲ کنید، تایمرها ۲×PCLK می‌شوند و همهٔ ARRها غلط از آب درمی‌آیند).
- سوئیچ `SYSCLK` به PLL و انتظار تا منبع واقعاً PLL شود.
- متغیر `SystemCoreClock = SYSCLK_HZ` دستی به‌روز می‌شود.

کلاک ADC جداگانه در `adc_dma_init` روی **PCLK/2 = ۲۴ مگاهرتز** سنکرون تنظیم می‌شود (`LL_ADC_CLOCK_SYNC_PCLK_DIV2`)، نه HSI14. USART1 صریحاً روی `LL_RCC_USART1_CLKSOURCE_PCLK1` است. IWDG از LSI حدود ۴۰ کیلوهرتز تغذیه می‌شود، مستقل از SYSCLK.

---

## ۵) پیکربندی پریفرال‌ها و ریاضی آن‌ها

### ۵.۱ پوش‌پول: TIM1 + TIM3، ۲۵ کیلوهرتز، ۱۸۰ درجه

فایل: `Src/pwm_pushpull.c`. PWM_B = TIM1_CH1 روی PA8 (مستر). PWM_A = TIM3_CH1 روی PA6 (اسلیو). مکمل TIM1 (CH1N=PA7) برای فن اشغال است؛ به‌همین خاطر از دو تایمر جدا استفاده شده.

**دوره:**

\[
\mathrm{ARR} = \mathtt{PUSHPULL\_ARR} = 48\,\mathrm{MHz}/25\,\mathrm{kHz} - 1 = 1919
\]

یک دوره = ۱۹۲۰ شمارش = ۴۰µs. هر دو تایمر edge-aligned، PWM mode 1 (خروجی فعال وقتی `CNT < CCR`)، preload برای ARR و CCR.

**همگام‌سازی (RM0360 جدول ۴۸):** TIM1 `MMS = Enable` یعنی TRGO همان سطح `CEN` است. TIM3 `SMS = Trigger` و `TS = ITR0` که برای TIM3 برابر TIM1 است. با بالا رفتن `CEN` تایمر ۱، تایمر ۳ شروع می‌شود ولی ریست نمی‌شود.

**فاز ۱۸۰ درجه** در `pwm_pp_start`: بعد از یک رویداد Update (تا shadowهای ARR/CCR بارگذاری شوند — UG مقدار CNT را صفر می‌کند)، سپس:

```c
LL_TIM_SetCounter(TIM1, 0);
LL_TIM_SetCounter(TIM3, (PUSHPULL_ARR + 1u) / 2u);  /* 960 */
pins_af();
LL_TIM_EnableCounter(TIM1);   /* TRGO=Enable، TIM3 در Trigger mode استارت می‌شود */
```

کل `pwm_pp_start` بین `__disable_irq` / `__enable_irq` است تا EXTI وسط استارت نتواند تایمر را بکشد و بقیهٔ تابع دوباره روشن‌شان کند.

**حد duty و dead-time نرم‌افزاری:**

```c
/* pwm_pp.c — apply_ccr */
ccr = (duty_q15 * (PUSHPULL_ARR + 1u)) >> 15;
```

`PUSHPULL_DUTY_MAX_Q15 = 15400` یعنی \(15400/32768 \approx 0.470\). پس CCR حداکثر = \(15400 \times 1920 / 32768 = 901\).

- TIM1 (PWM_B) روشن در بازهٔ CNT = `[0, 901)`
- TIM3 CNT = TIM1 CNT + 960 (مدول ۱۹۲۰)، روشن وقتی TIM3 CNT در `[0, 901)` است یعنی TIM1 در `[960, 1861)`

فاصلهٔ هر دو خاموش: ۹۰۱ تا ۹۶۰ و ۱۸۶۱ تا ۱۹۲۰ = ۵۹ شمارش = \(59/48\,\mathrm{MHz} \approx 1.23\,\mu\mathrm{s}\). باند خواسته‌شده ۰.۸ تا ۱.۲µs بود؛ کمی بالاتر از ۱.۲ ایمن‌تر است (همپوشانی هرگز رخ نمی‌دهد).

با تغییر duty، CCR هر دو تایمر preload است و روی Update همان تایمر اعمال می‌شود (۲۰µs اختلاف فاز). چون هر دو همیشه ≤ ۰.۴۷ می‌مانند، در گذار هم همپوشانی پیش نمی‌آید.

در لحظهٔ استارت CCR=0 است؛ PWM mode 1 هیچ‌وقت پایه را ۱ نمی‌کند. بنابراین اعمال AF قبل از `CEN` بی‌خطر است. TIM1 به‌عنوان advanced timer نیاز به **MOE** دارد (`LL_TIM_EnableAllOutputs`). TIM3 ندارد.

قطبیت خروجی با `PWM_A_OUTPUT_POLARITY_INVERT` و `PWM_B_OUTPUT_POLARITY_INVERT` در `config.h` قابل معکوس کردن است (الان هر دو ۰، اکتیو-های). روی شماتیک PWM_B به HIN می‌رود و PWM_A از طریق اینورتر T3 به LIN. **قبل از وصل ترانس GA و GB را با اسکوپ ببینید.**

قطع اضطراری `pwm_pp_emergency_off`: اول پایه‌ها GPIO و LOW، بعد صفر کردن MOE و CCxE و CEN. اگر اول MOE صفر شود و پایه هنوز AF باشد، با `OSSI=0` خروجی Hi-Z می‌شود نه پایین.

### ۵.۲ SPWM: TIM14، ۴۰ کیلوهرتز، LUT، مقیاس دامنه

فایل‌ها: `Src/spwm.c`، `Inc/sine_lut.h`. پایه: PA4، TIM14_CH1، AF4.

\[
\mathrm{ARR} = \mathtt{SPWM\_ARR} = 48\,\mathrm{MHz}/40\,\mathrm{kHz} - 1 = 1199
\]

دورهٔ حامل = ۲۵µs. تعداد نمونه در سیکل `MAINS_FREQ_HZ` (۵۰): \(\mathtt{SPWM\_FREQ\_HZ}/50 = 800 = \mathtt{SPWM\_SAMPLES\_PER\_CYCLE}\).

LUT ربع‌موج ۲۰۰ نقطه، Q15 (۰..۳۲۷۶۷)، در `sine_lut_q15[]`. بازسازی در `lut_mag`:

| ایندکس | مقدار |
|---|---|
| 0..199 | `sine_lut_q15[idx]` (از صفر تا نزدیک قله) |
| 200..399 | `sine_lut_q15[399-idx]` (قله تا صفر) |
| 400..599 | `sine_lut_q15[idx-400]` (نیمهٔ منفی، فقط قدرمطلق) |
| 600..799 | `sine_lut_q15[799-idx]` |

قطبیت نیم‌سیکل را آنفولدر می‌سازد، نه علامت CCR. CCR همیشه نامنفی است:

```c
/* ccr_from_index */
mag = lut_mag(idx);                       /* Q15 */
mag = (mag * amp) >> 15;                  /* × دامنه */
ccr = (mag * (SPWM_ARR + 1u)) >> 15;      /* 0 .. 1200 */
```

`SPWM_DUTY_MAX_Q15 = 31129` حدود ۰.۹۵ است تا duty ۱۰۰٪ برای بوت‌استرپ IR2104 ساخته نشود. ضرب‌ها در `uint32_t` جا می‌شوند.

هر Update تایمر ۱۴ (`spwm_on_update_isr`، اولویت ۱):

1. ایندکس یکی زیاد می‌شود و در ۸۰۰ wrap می‌کند.
2. CCR پیش‌بارگذاری‌شده برای **دورهٔ بعدی** نوشته می‌شود (یک نمونه یعنی ۲۵µs تأخیر نسبت به GPIO آنفولدر؛ داخل پنجرهٔ ۳۰۰µs قابل قبول است).
3. بلافاصله `unfolder_update_from_index(idx)` صدا زده می‌شود.

`spwm_start` دامنه را صفر می‌کند، UG می‌زند، CNT را صفر می‌کند، AF می‌گذارد، UIE و CEN را روشن می‌کند؛ کل کار با IRQ غیرفعال. اولین دوره CCR=0 است؛ از اولین Update ایندکس از ۱ شروع می‌شود. `spwm_emergency_off` اول پایه را GPIO-LOW می‌کند، بعد وقفه و کانال و شمارنده را می‌بندد.

### ۵.۳ آنفولدر و گذر از صفر

فایل: `Src/unfolder.c`. GPIO: H-BRIDGE-A = PB4، H-BRIDGE-B = PB3. هر دو ابتدا پایین. فقط از ISR تایمر ۱۴ (و توابع start/stop/emergency) نوشته می‌شوند.

`UNFOLDER_DEADTIME_SAMPLES = 12` یعنی ۱۲ × ۲۵µs = ۳۰۰µs هر دو پایه خاموش، اطراف دو صفر LUT (ایندکس ۰ و ۴۰۰). با `half = 6`:

- هر دو خاموش اگر `idx < 6` یا `idx >= 794` (اطراف ۰)
- یا اگر `idx` در `[394, 406)` (اطراف ۴۰۰)

خارج از این پنجره‌ها: اگر `idx < 400` نیم‌سیکل مثبت است. با `UNFOLDER_A_IS_POSITIVE=1` در مثبت ابتدا B پایین سپس A بالا می‌شود (ترتیب در کد عمدی است تا لحظه‌ای هر دو ۱ نباشند). در نیمهٔ منفی برعکس. اگر روی اسکوپ ولتاژ خروجی وارونه بود همین ماکرو را صفر کنید.

`unfolder_emergency_off` هر دو را فوری پایین می‌گذارد و `s_running` را false می‌کند.

### ۵.۴ ADC + DMA و تبدیل به ولت / آمپر

فایل‌ها: `Src/adc_dma.c`، `Src/measure.c`. TIM14 خروجی TRGO ندارد؛ ADC به‌صورت **پیوسته** با DMA حلقوی نمونه‌برداری می‌کند، نه با تریگر تایمر. حلقهٔ کنترل هر ۱ms آخرین مقدار فیلترشده را می‌خواند.

ترتیب در `adc_dma_init` مطابق RM0360 بند ۱۲.۳.۲:

1. کلاک ADC و یک خواندن dummy از `ADC1->ISR`
2. کلاک سنکرون PCLK/2 = ۲۴ مگاهرتز
3. اطمینان از `ADEN=0`
4. **کالیبراسیون** (`ADCAL`) — در این لحظه `DMAEN` هنوز صفر است
5. ۱۲ بیت، راست‌چین، sample time مشترک **۴۱.۵ سیکل** (حدود ۱.۷۳µs در ۲۴ مگاهرتز؛ برای امپدانس تونن حدود ۲.۲ کیلواهم تقسیم‌کننده‌ها کافی است)
6. تریگر نرم‌افزاری، حالت continuous، overrun = overwrite
7. کانال‌ها: `CH0 | CH1 | CH3 | CH5`

روی F0 اسکن به **ترتیب شمارهٔ کانال** است، نه ترتیب ثبت در کد. پس بافر DMA دقیقاً با enum در `adc_dma.h` می‌خواند:

| ایندکس | کانال | نت | نماد |
|---|---|---|---|
| `ADC_IDX_IOUT` = 0 | IN0 | C_FB | جریان |
| `ADC_IDX_NTC` = 1 | IN1 | NTC | دما (raw) |
| `ADC_IDX_VBUS` = 2 | IN3 | DCBUS_VFB | باس |
| `ADC_IDX_VBAT` = 3 | IN5 | BATT_FB | باتری |

DMA1 Channel 1، ۱۶ بیت، circular، حافظه افزایشی. بافر `s_raw[]` از نوع `volatile` است. تبدیل چهار کانال حدود \(4 \times (41.5+12.5)/24\,\mathrm{MHz} \approx 9\,\mu\mathrm{s}\) طول می‌کشد. `adc_dma_start` بعد از ADEN کمی صبر می‌کند تا ADRDY، سپس `ADSTART`.

تبدیل در `measure_tick_1ms` با ماکروهای `VBAT_NUM`/`VBAT_DEN`، `VBUS_NUM`/`VBUS_DEN`، `IOUT_NUM`/`IOUT_DEN` در `config.h` (صحیح، بدون float):

\[
\begin{aligned}
V_\mathrm{bat,mV} &= \mathrm{adc} \times 73800 / 4095
  && \text{۴۷k+۲.۲k روی ۲.۲k} \\
V_\mathrm{bus,mV} &= \mathrm{adc} \times (3300 \times 5422) / (4095 \times 22)
  && \text{۲×۲۷۰k+۲.۲k روی ۲.۲k، حدود } 198.608\times\mathrm{adc} \\
I_\mathrm{out,mA} &= \mathrm{adc} \times 33000 / 4095
  && \text{شنت ۰.۱Ω، فرض بهرهٔ ۱}
\end{aligned}
\]

ضرب باس در `uint64_t` انجام می‌شود تا سرریز نشود. فیلتر IIR با `MEAS_IIR_SHIFT=3` یعنی \(y \leftarrow y + (x-y)/8\)، ثابت زمانی حدود ۸ms. نمونهٔ اول فیلتر را seed می‌کند تا از صفر آرام بالا نیاید و تریپ UV دروغین ندهد.

NTC به صورت raw می‌ماند (۱۰k پول‌آپ به ۳.۳ ولت، NTC به زمین؛ B=۳۹۵۰ فرض شده). ADC کمتر = گرم‌تر.

### ۵.۵ فرمت تله‌متری UART

`uart_init`: USART1 فقط TX، ۸N1، ۱۶× oversampling، baud `SYSCLK/115200` → BRR حدود ۴۱۷، خطا کمتر از ۰.۱٪. بعد از UE منتظر TEACK می‌ماند. TX روی PB6 با پول‌آپ.

بافر حلقوی ۲۵۶ بایت. ISR در `TXE` یک بایت می‌فرستد. `kick_tx` فقط وقتی TXEIE خاموش است پمپ را راه می‌اندازد تا با ISR مسابقه ندهد.

در شروع یک بار این بنر می‌آید:

```
UPS FW STM32F030K6T6 48MHz 25kHz-PP 40kHz-SPWM
```

سپس هر `TELEMETRY_PERIOD_MS` (۲۰۰ms) یک خط، ساخته‌شده در `emit_line`:

```
t=<ms> st=<state> fault=<name> vbat=<mV> vbus=<mV> iout=<mA> ntc=<raw> duty=<q15> amp=<q15> retry=<n> mains=<0|1> cf=<0|1>
```

| فیلد | منبع | واحد / معنا |
|---|---|---|
| `t` | `bsp_millis()` | میلی‌ثانیه از استارت |
| `st` | `sm_state_name` | `INIT` `LINE` `STANDBY` `SOFTSTART` `BACKUP` `FAULT` `LOCKOUT` |
| `fault` | `protect_fault_name` | `NONE` `OC` `VBUS_OV` `VBUS_UV` `VBAT_UV` `VBAT_OV` `OT` `LOCKOUT` (enum: `FAULT_*`) |
| `vbat` | `measure_vbat_mv` | میلی‌ولت |
| `vbus` | `measure_vbus_mv` | میلی‌ولت (۳۲۰۰۰۰ = ۳۲۰ ولت) |
| `iout` | `measure_iout_ma` | میلی‌آمپر (فرض بهره ۱) |
| `ntc` | `measure_ntc_raw` | شمارش ADC فیلترشده؛ کمتر = گرم‌تر |
| `duty` | `pwm_pp_get_duty_q15` | ۰..۱۵۴۰۰ معادل ۰..۰.۴۷ |
| `amp` | `spwm_get_amplitude_q15` | دامنه SPWM، ۰..۳۱۱۲۹ |
| `retry` | `protect_retry_count` | تعداد خطا در پنجرهٔ جاری |
| `mains` | `line_mains_present` | ۱ بعد از debounce: برق هست |
| `cf` | `io_inverter_allowed` | ۱ اگر ۱CF اجازهٔ اینورتر می‌دهد |

نمونه:

```
t=12345 st=BACKUP fault=NONE vbat=12400 vbus=319800 iout=250 ntc=2100 duty=8000 amp=28000 retry=0 mains=0 cf=1
```

RX وجود ندارد؛ فرمان از UART فعلاً پیاده نشده است.

### ۵.۶ IWDG

`bsp_iwdg_init` / `bsp_iwdg_kick` در `bsp.c`. LSI روشن می‌شود، پیش‌تقسیم /۶۴، reload = `IWDG_RELOAD` (۱۲۵۰). با LSI نوعی ۴۰ کیلوهرتز: \(1250 / (40000/64) = 2.0\) ثانیه (در تلورانس LSI حدود ۱.۵ تا ۲.۷ ثانیه). هر تیک ۱ms در `main` kick می‌شود. اگر حلقهٔ اصلی یا یک ISR که برنمی‌گردد گیر کند، MCU ریست می‌شود.

هنگام توقف هسته در breakpoint، `DBGMCU` بیت `DBG_IWDG_STOP` را می‌گیرد تا دیباگ Keil/ST-Link باعث ریست نشود. بعد از ریست IWDG پایه‌ها دوباره تا اجرای `bsp_gpio_init` شناورند؛ پول‌دان گیت باید MOSFET را نگه دارد.


---

## ۶) وقفه‌ه## ۶) وقفه‌ها: فهرست، اولویت، کار ISR، بودجهٔ زمانی، متغیرهای مشترک

NVIC روی Cortex-M0 فقط چهار سطح اولویت دارد (دو بیت). اولویت عددی **کوچکتر** یعنی مهم‌تر. اعداد از `config.h` (`IRQ_PRIO_*`):

| منبع | Handler | اولویت | دوره / شرط | کار ISR |
|---|---|---|---|---|
| EXTI خط ۵ (و ۴..۱۵ همین بردار) | `EXTI4_15_IRQHandler` → `protect_on_err_current_isr` | **۰** (`IRQ_PRIO_EXTI`) | لبهٔ بالارونده PB5 | کشتن فوری PWM_SINE، آنفولدر، پوش‌پول و رله؛ فقط پرچم `s_oc_irq=true`. اعلام خطا و شمارش retry در ISR نیست، در `protect_tick_1ms` است |
| TIM14 Update | `TIM14_IRQHandler` → `spwm_on_update_isr` | **۱** (`IRQ_PRIO_SPWM`) | هر ۲۵µs وقتی SPWM روشن است | ایندکس LUT، نوشتن CCR، به‌روز کردن GPIO آنفولدر |
| ADC / DMA1 Ch1 | `ADC1_IRQHandler` / `DMA1_Channel1_IRQHandler` | ۲ (`IRQ_PRIO_ADC`) در NVIC | عملاً بی‌کار | بدنه خالی یا `adc_dma_on_tc_isr()` خالی؛ پر بودن بافر با DMA circular است |
| SysTick | `SysTick_Handler` → `bsp_systick_tick` | **۳** (`IRQ_PRIO_SYSTICK`) | هر ۱ms | افزایش `s_millis` |
| USART1 TXE | `USART1_IRQHandler` → `uart_on_txe_isr` | **۳** (`IRQ_PRIO_UART`) | وقتی بافر TX خالی و داده هست | یک بایت از حلقه بیرون، خاموش کردن TXEIE در صورت خالی شدن |

اولویت‌ها در `protect_init`، `spwm_init` (و enable در start)، `uart_init`، `bsp_systick_init` و `adc_dma_init` با `NVIC_SetPriority` / `NVIC_EnableIRQ` تنظیم می‌شوند. روی M0 گروه‌بندی اولویت پیچیده‌ای وجود ندارد.

`NMI_Handler` و `HardFault_Handler` در `stm32f0xx_it.c` ابتدا `bsp_force_outputs_safe` را صدا می‌زنند (پایه‌ها GPIO-LOW، تایمرها خاموش، DMA/ADC/USART خاموش، `POWER_EN` روشن می‌ماند) و بعد در حلقهٔ ابدی می‌مانند. IWDG بعداً ریست می‌کند. `HardFault` این تراشه بانک تشخیصی ندارد.

```mermaid
flowchart TB
  A["TIM14_IRQ every 25 us: update CCR + unfolder GPIO"]
  B["can be preempted by EXTI4_15 prio 0: GPIO-low kill path"]
  C["SysTick 1 ms and USART TXE prio 3 run only when TIM14 is not in ISR"]
  D["main 1 ms work only between ISRs: measure, line, SM, control, UART, IWDG"]
  A --> B
  A -.-> C
  C --> D
```

**بودجهٔ زمانی (برآورد روی ۴۸ مگاهرتز، حدود ۴۸ سیکل در میکروثانیه):**

- `spwm_on_update_isr` + `unfolder_update_from_index`: چند ده دستور (جدول LUT، دو ضرب شیفت، نوشتن CCR و حداکثر دو GPIO). بودجهٔ راحت کمتر از ۵µs، در بدترین حالت باید خیلی زیر ۱۵µs یعنی زیر ۶۰٪ دوره بماند. اگر TIM14 overrun کند شکل سینوس خراب می‌شود.
- `protect_on_err_current_isr`: مسیر GPIO-LOW است و **delay ندارد** (پالس ۲۰۰µs ریست لاتچ در ISR نیست). چند میکروثانیه کافی است؛ می‌تواند TIM14 را قطع کند و باید سریع برگردد.
- SysTick فقط یک افزایش شمارنده است.
- USART حداکثر یک بایت در هر ورود.
- کار ۱ms در `main` و `sm_tick_1ms` (اندازه‌گیری، debounce، PI، ساخت خط UART، و در صورت خطا `protect_pulse_reset_latch` با ۲۰۰µs انتظار) باید خیلی زیر ۱ms تمام شود؛ وگرنه تیک‌ها روی هم می‌افتند و نرم‌افزار با `last_ms++` یکی‌یکی جبران می‌کند ولی تله‌متری و IWDG دیرتر kick می‌شوند.

**متغیرهای مشترک و اتمی بودن:**

| متغیر | نویسنده | خواننده | حفاظت |
|---|---|---|---|
| `s_raw[]` در adc_dma | DMA | `measure_tick_1ms` | `volatile`؛ هر عنصر ۱۶ بیت هم‌تراز، روی M0 اتمیک است |
| `s_millis` | SysTick | همه | `volatile uint32_t`؛ خواندن ۳۲ بیتی روی M0 اتمیک نیست ولی کاربرد timeout است |
| `s_head` / `s_tail` UART | main و USART ISR | یکدیگر | `volatile`؛ `kick_tx` فقط اگر TXEIE خاموش باشد |
| `s_idx`, `s_amp`, `s_running` در SPWM | ISR یا start/stop با IRQ off | control / SM / telemetry | دامنه با نوشتن ۱۶/۳۲ بیتی؛ ISR مقدار را در همان تیک می‌خواند |
| `s_duty_q15` پوش‌پول | control در thread | telemetry / apply_ccr | همان الگو |
| `s_oc_irq` | EXTI ISR | `protect_tick_1ms` / `protect_clear_*` | `volatile bool`؛ ISR فقط همین را (بعد از کشتن PWM) set می‌کند |
| `s_fault`, `s_lockout`, شمارنده‌های retry | فقط thread (`protect_tick_1ms` و توابع clear) | SM در همان thread | `s_fault` از نوع `volatile` است ولی از ISR نوشته نمی‌شود |
| پرچم‌های `s_pwm_running` و مشابه | start/stop با `__disable_irq` | thread و EXTI | بخش بحرانی کوتاه |

قانون کلی: هر تابع `*_emergency_off` باید از ISR هم امن باشد (بدون delay طولانی، بدون انتظار پرچم). `protect_pulse_reset_latch` شامل `bsp_delay_us(PROTECT_LATCH_RESET_US)` است و **فقط از thread** صدا زده می‌شود: هم در `protect_tick_1ms` بلافاصله بعد از اعلام خطای غیر-lockout، هم در `protect_try_clear_for_retry` و `protect_clear_on_line`.

---

## ۷) ماشین حالت

فایل: `Src/state_machine.c`. حالت‌ها در `state_machine.h`:

`ST_INIT`, `ST_LINE`, `ST_STANDBY`, `ST_SOFTSTART`, `ST_BACKUP`, `ST_FAULT`, `ST_LOCKOUT`.

زمان حضور در حالت جاری در `s_state_ms` شمرده می‌شود. ورود به حالت‌ها از طریق `enter` و توابع `go_line` / `go_standby` / `go_softstart` / `go_backup` / `go_fault` است.

```mermaid
flowchart TB
  START([sm_init]) --> INIT[ST_INIT]
  INIT -->|"50 ms + mains"| LINE[ST_LINE]
  INIT -->|"50 ms + 1CF allow + inputs OK"| SS[ST_SOFTSTART]
  INIT -->|"50 ms otherwise"| STBY[ST_STANDBY]

  LINE -->|"mains lost + allow + OK"| SS
  LINE -->|"mains lost otherwise"| STBY
  STBY -->|mains present| LINE
  STBY -->|"1CF allow + inputs OK"| SS

  SS -->|mains returns| LINE
  SS -->|"1CF drops"| STBY
  SS -->|"SPWM on and t >= 420 ms"| BK[ST_BACKUP]
  SS -->|"protect_tick new fault"| FLT[ST_FAULT]

  BK -->|mains returns| LINE
  BK -->|"1CF drops"| STBY
  BK -->|"protect_tick new fault"| FLT

  FLT -->|mains present| LINE
  FLT -->|"try_clear retry + 1CF + OK"| SS
  FLT -->|"protect_is_latched"| LOCK[ST_LOCKOUT]
  LOCK -->|mains present| LINE
```

نکته: `protect_tick_1ms` در **ابتدای هر تیک** (برای همهٔ حالت‌ها) صدا زده می‌شود. اگر همین تیک خطای جدید بدهد، `go_fault()` اجرا و بقیهٔ `switch` رد می‌شود. `go_fault` اگر `protect_is_latched()` (یعنی lockout) باشد مستقیماً وارد `ST_LOCKOUT` می‌شود.

### ۷.۱ اقدامات ورود به هر حالت

| تابع / حالت | اقدام |
|---|---|
| `sm_init` → `ST_INIT` | `io_power_en(true)`، `all_power_stage_off()`، صفر کردن زمان |
| `go_line` → `ST_LINE` | `all_power_stage_off()`، `io_power_en(true)`، `protect_clear_on_line()` (پاک‌کردن retry و **حتی lockout** + پالس ریست لاتچ). `POWER_EN` روشن می‌ماند |
| `go_standby` → `ST_STANDBY` | `all_power_stage_off()`، `POWER_EN` روشن. آمادهٔ استارت، خروجی خاموش |
| `go_softstart` → `ST_SOFTSTART` | ابتدا همه چیز خاموش، `POWER_EN` روشن، `control_reset_and_softstart()` (انتگرال و `s_vref_mv` از **صفر**، duty و دامنه صفر، `s_frozen=false`)، سپس `pwm_pp_start()`. SPWM هنوز خاموش است. `s_ss_inverter_on=false` |
| `go_backup` → `ST_BACKUP` | فقط `enter`؛ رله و SPWM قبلاً در SOFTSTART روشن شده‌اند |
| `go_fault` → `ST_FAULT` یا `ST_LOCKOUT` | `all_power_stage_off()`، `POWER_EN` روشن؛ اگر `protect_is_latched()` آنگاه `ST_LOCKOUT` |

`all_power_stage_off`: به‌ترتیب `spwm_stop`، `unfolder_stop`، `pwm_pp_stop`، `io_relay(false)`، `io_buzz(false)`، `control_freeze`.

### ۷.۲ شرایط انتقال (داخل `sm_tick_1ms`)

هر تیک ابتدا `s_state_ms++`، بعد LED و فن، بعد:

```c
inverter_run = (s_state == ST_SOFTSTART || s_state == ST_BACKUP);
if (protect_tick_1ms(inverter_run)) { go_fault(); return; }
if (protect_is_latched() && s_state != ST_LOCKOUT && s_state != ST_LINE) {
    go_fault(); return;
}
```

آرگومان `inverter_run` مشخص می‌کند آیا تریپ‌های نرم‌افزاری (OV/UV/OT/باتری/اضافه‌جریان نرم‌افزاری) فعال باشند. مسیر سخت‌افزاری `ERR_CURRENT` از EXTI همیشه کار می‌کند؛ اگر `s_oc_irq` در هر حالتی بالا باشد، `protect_tick_1ms` همان تیک `FAULT_OVERCURRENT` را اعلام می‌کند (حتی در LINE — در آن صورت SM به FAULT می‌رود و اگر برق هنوز باشد تیک بعد با `go_line` برمی‌گردد و پنجرهٔ retry پاک می‌شود).

سپس `switch (s_state)`:

**`ST_INIT`:** تا ۵۰ms (عدد ثابت در کد، نه ماکرو) صبر برای پایدار شدن ADC/debounce. بعد اگر `line_mains_present()` → `go_line`. وگرنه اگر `io_inverter_allowed()` و `protect_inputs_ok_for_start()` → `go_softstart`. وگرنه `go_standby`.

**`ST_LINE`:** تا برق حاضر است می‌ماند. با قطع برق (بعد از debounce سی‌میلی‌ثانیه): اگر ۱CF اجازه بدهد و ورودی‌ها سالم باشند → `go_softstart`، وگرنه `go_standby`.

**`ST_STANDBY`:** برگشت برق → `go_line`. یا اگر ۱CF اجازه بدهد و ورودی‌ها سالم باشند → `go_softstart`.

**`ST_SOFTSTART`:**
- برگشت برق → `go_line` (اینورتر هرگز با برق شهر موازی نمی‌شود).
- افت ۱CF → `go_standby`.
- در غیر این صورت `control_tick_1ms(true)`.
- وقتی هنوز `s_ss_inverter_on` صفر است و `measure_vbus_mv() >= (VBUS_REF_MV - 25000u)` (یعنی ≥ ۲۹۵ ولت) **و** `s_state_ms >= 80`: `unfolder_start()` سپس `spwm_start()` و پرچم یک.
- سپس اگر SPWM استارت شده و `s_state_ms >= (PUSHPULL_SOFTSTART_MS + LINE_TRANSFER_DELAY_MS)` یعنی ۴۰۰ + ۲۰ = **۴۲۰ms**: `io_relay(true)` و `go_backup()`.

**`ST_BACKUP`:** برق → `go_line`؛ افت ۱CF → `go_standby`؛ در غیر این صورت `control_tick_1ms(true)`.

**`ST_FAULT`:** برق → `go_line`. اگر `protect_try_clear_for_retry()` موفق باشد و ۱CF اجازه بدهد و `protect_inputs_ok_for_start()` → `go_softstart`. وگرنه اگر `protect_is_latched()` → `enter(ST_LOCKOUT)` (بدون `go_fault` دوباره).

**`ST_LOCKOUT`:** فقط با برگشت برق به `go_line` می‌رود (و در آنجا `protect_clear_on_line` قفل را هم پاک می‌کند). بدون برق، نیاز به ریست MCU است.

### ۷.۳ LED و فن

`led_tick`: دورهٔ توگل بر حسب حالت (نیمه‌دوره نیست؛ هر `period` میلی‌ثانیه یک بار `io_led_toggle`):

| حالت | دوره | اثر ظاهری |
|---|---|---|
| `ST_LINE` | `LED_LINE_PERIOD_MS` = ۱۰۰۰ms | چشمک آهسته |
| `ST_STANDBY` | ۲۰۰۰ms (ثابت در کد) | خیلی آهسته |
| `ST_SOFTSTART` | ۴۰۰ms | متوسط |
| `ST_BACKUP` | `LED_BACKUP_PERIOD_MS` = ۲۰۰ms | چشمک تند |
| `ST_FAULT` | `LED_FAULT_PERIOD_MS` = ۸۰ms | خیلی تند |
| `ST_LOCKOUT` | — | **روشن ثابت** (`io_led(true)` و return) |
| `ST_INIT` (default) | ۱۰۰۰ms | مثل LINE |

`fan_tick` **فقط بر اساس NTC** است؛ در BACKUP/SOFTSTART به‌صورت اجباری روشن نمی‌شود. روشن وقتی `ntc <= NTC_FAN_ON_ADC` (۱۶۰۰)، خاموش با پسماند وقتی `ntc >= NTC_FAN_OFF_ADC` (۱۸۰۰). چون ADC کمتر = گرم‌تر، آستانهٔ روشن باید کوچکتر از خاموش باشد.

---

## ۸) حلقه‌های کنترل

فایل: `Src/control.c`. فقط از `sm_tick_1ms` در `ST_SOFTSTART` و `ST_BACKUP` با آرگومان `true` هر ۱ms اجرا می‌شود. اگر `s_frozen` باشد فوراً برمی‌گردد.

### ۸.۱ سافت‌استارت مرجع باس

`control_reset_and_softstart`: انتگرال صفر، `s_vref_mv = 0` (از صفر، نه از ولتاژ لحظه‌ای باس)، duty و دامنه صفر، `s_frozen = false`. سپس هر تیک:

```c
if (s_vref_mv < VBUS_REF_MV) {          /* 320000 mV */
    s_vref_mv += VBUS_SOFTSTART_MV_PER_MS;  /* 800 mV/ms */
    if (s_vref_mv > VBUS_REF_MV)
        s_vref_mv = VBUS_REF_MV;
}
```

از صفر تا ۳۲۰ ولت دقیقاً ۴۰۰ms طول می‌کشد (`PUSHPULL_SOFTSTART_MS`). پوش‌پول از ابتدای SOFTSTART با duty صفر روشن است و PI مرجعِ در حال رمپ را دنبال می‌کند.

### ۸.۲ PI ولتاژ باس

خطا به میلی‌ولت، duty به Q15 (۰..۳۲۷۶۷ نمایش ۰..۱، سقف عملی `PUSHPULL_DUTY_MAX_Q15=15400` ≈ ۰.۴۷). بهره‌ها Q8 هستند: `VBUS_KP_Q8=40` یعنی \(K_p=40/256\approx0.156\)، `VBUS_KI_Q8=8` یعنی \(K_i=8/256=0.03125\) واحد duty-Q15 بر میلی‌ولت بر میلی‌ثانیه.

**جزئیات پیاده‌سازی مهم است:** `s_integ` در مقیاس `duty_q15 * 256` ذخیره می‌شود (کامنت خود فایل). انتگرال **قبل از تقسیم** جمع می‌شود و به منفی نمی‌رود:

```c
int32_t err = (int32_t)s_vref_mv - (int32_t)measure_vbus_mv();

s_integ += (int32_t)VBUS_KI_Q8 * err;          /* نه >> 8 در همین خط */
if (s_integ > VBUS_INTEGRAL_MAX_Q15)           /* DUTY_MAX * 256 */
    s_integ = VBUS_INTEGRAL_MAX_Q15;
if (s_integ < 0)
    s_integ = 0;                               /* anti-windup یک‌طرفه */

int32_t duty = ((int32_t)VBUS_KP_Q8 * err) / 256 + s_integ / 256;
if (duty < 0) duty = 0;
if (duty > (int32_t)PUSHPULL_DUTY_MAX_Q15)
    duty = (int32_t)PUSHPULL_DUTY_MAX_Q15;
pwm_pp_set_duty_q15((uint16_t)duty);
```

`VBUS_INTEGRAL_MAX_Q15 = (int32_t)PUSHPULL_DUTY_MAX_Q15 * 256` پس سهم انتگرال در duty بین ۰ و ۱۵۴۰۰ محدود است. تناسبی می‌تواند موقتاً منفی شود و با انتگرال جمع شود، ولی duty نهایی منفی نمی‌ماند.

واحد شهودی: خطای ۱ ولت (۱۰۰۰mV) سهم تناسبی \(40\times1000/256\approx156\) واحد Q15 ≈ ۰.۵٪ duty می‌دهد. انتگرال با خطای پایدار ۱ ولت هر میلی‌ثانیه \(8\times1000/256\approx31\) واحد Q15 به duty اضافه می‌کند و در کمتر از نیم ثانیه به سقف می‌رسد. این ضرایب نقطهٔ شروع محافظه‌کارانه‌اند و باید روی برد با بار واقعی تنظیم شوند. سرریز `int32` برای خطاهای معقول (باس ۰ تا حدود ۴۰۰ ولت) رخ نمی‌دهد: حتی `8 * 400000` در هر تیک در `int32` جا می‌شود و سقف انتگرال خیلی زودتر می‌گیرد.

`control_freeze`: `s_frozen=true`، انتگرال و `s_vref_mv` صفر. duty را خودش صفر نمی‌کند؛ کامنت هدر می‌گوید ماژول‌های PWM قبلاً duty را صفر کرده‌اند.

### ۸.۳ Feedforward دامنهٔ SPWM

پس از به‌روز کردن duty، دامنه از نسبت ولتاژ نامی به ولتاژ اندازه‌گیری‌شده ساخته می‌شود:

```c
uint16_t amp = 0;
if (vbus >= VBUS_FF_MIN_MV) {          /* 200000 mV */
    uint32_t amp32 = ((uint32_t)SPWM_DUTY_MAX_Q15 * (uint32_t)(VBUS_FF_NOM_MV / 100u))
                     / (vbus / 100u);
    if (amp32 > SPWM_DUTY_MAX_Q15) amp32 = SPWM_DUTY_MAX_Q15;
    amp = (uint16_t)amp32;
}
```

در باس نامی ۳۲۰ ولت: \(31129 \times 3200 / 3200 = 31129\) یعنی همان سقف ≈۰.۹۵. اگر باس از ۳۲۰ بالاتر برود دامنه پایین می‌آید؛ اگر بین ۲۰۰ و ۳۲۰ باشد دامنه تا سقف بالا می‌رود. زیر ۲۰۰ ولت (`VBUS_FF_MIN_MV`) دامنه صفر می‌ماند (مقسوم‌علیه هم کلمپ می‌شود). تقسیم بر ۱۰۰ برای جا شدن ضرب در `uint32_t` است.

خروجی AC **فیدبک ولتاژ ندارد**؛ این فقط پیش‌خور است. بار غیرخطی، خطای تقسیم‌کننده و اشباع القاگر روی RMS اثر می‌گذارند.

### ۸.۴ Foldback جریان و نگه‌داشتن دامنه روی صفر

اگر `iout >= IOUT_MAX_MA` (۱۸۰۰mA) دامنه صفر می‌شود. اگر بین `IOUT_FOLDBACK_MA` (۱۴۰۰mA) و ۱۸۰۰ باشد، به‌صورت خطی کم می‌شود:

\[
\mathrm{amp} \leftarrow \mathrm{amp}\times(1800-i_{\mathrm{out}})/(1800-1400).
\]

این محدودکنندهٔ نرم است، جایگزین حفاظت سخت‌افزاری OC یا تریپ نرم‌افزاری `IOUT_MAX_MA+200` در `protect.c` نیست. مقیاس جریان با فرض بهرهٔ ۱ است.

سپس دامنه **اجباری صفر** می‌ماند اگر:

- مرجع از ۲۰ ولت گذشته و باس بیش از ۲۰ ولت از مرجعِ در حال رمپ عقب است (`s_vref_mv > 20000 && vbus + 20000 < s_vref_mv`)، **یا**
- باس کمتر از نصف هدف نهایی است (`vbus < VBUS_REF_MV/2` یعنی ۱۶۰ ولت).

وقتی این شرط‌ها برقرار شد `spwm_set_amplitude_q15(amp)` همان مقدار feedforward/foldback را اعمال می‌کند. ماشین حالت جداگانه SPWM را وقتی باس ≥ ۲۹۵ ولت و حداقل ۸۰ms از ورود به SOFTSTART گذشته روشن می‌کند (بخش ۷).

---

## ۹) حفاظت‌ها

فایل: `Src/protect.c`، شناسه‌ها `fault_id_t` در `protect.h`:

`FAULT_NONE`, `FAULT_OVERCURRENT`, `FAULT_VBUS_OV`, `FAULT_VBUS_UV`, `FAULT_VBAT_UV`, `FAULT_VBAT_OV`, `FAULT_OVERTEMP`, `FAULT_LOCKOUT`.

نام تله‌متری: `NONE` `OC` `VBUS_OV` `VBUS_UV` `VBAT_UV` `VBAT_OV` `OT` `LOCKOUT`.

### ۹.۱ مسیر سریع `ERR_CURRENT` (گام‌به‌گام)

سخت‌افزار: مقایسه جریان، لاتچ ۷۴HC74، نت `ERR_CURRENT` به PB5. IR2104 طبقهٔ DcToSin پایهٔ `/SD` به +5G بسته شده؛ پس firmware **نمی‌تواند** از طریق SD درایور را خاموش کند و باید PWM_SINE را خودش پایین بکشد.

در `protect_init`: SYSCFG، `LL_SYSCFG_SetEXTISource(LL_SYSCFG_EXTI_PORTB, LL_SYSCFG_EXTI_LINE5)` (نیم‌بایت خط ۵ در `EXTICR2` — برای EXTI5 درست است، نه `EXTICR1`)، لبهٔ بالارونده، رویداد خاموش، پرچم پاک، IT روشن، اولویت ۰.

مسیر ISR (`protect_on_err_current_isr`) — عمداً کوتاه:

1. پاک کردن پرچم EXTI در خود `EXTI4_15_IRQHandler` (قبل از فراخوانی این تابع؛ وگرنه ISR دوباره وارد می‌شود). این را در `stm32f0xx_it.c` ببینید.
2. `spwm_emergency_off()` — PA4 فوری GPIO-LOW، بعد UIE/CCxE/CEN.
3. `unfolder_emergency_off()` — PB4 و PB3 پایین.
4. `pwm_pp_emergency_off()` — PA6 و PA8 GPIO-LOW، بعد MOE/CCxE/CEN.
5. `io_relay(false)`.
6. **فقط** `s_oc_irq = true`. در ISR تابع `declare_fault` یا پالس CLR یا افزایش retry نیست.

در تیک ۱ms، `protect_tick_1ms`:

- اگر `s_oc_irq && s_fault == FAULT_NONE` → `declare_fault(FAULT_OVERCURRENT)`.
- علاوه بر آن، اگر پایه هنوز بالا باشد و `inverter_should_run` و هنوز خطایی نباشد، همان خطا از مسیر پول (`io_err_current_raw`) اعلام می‌شود (پشتیبان اگر لبه از دست رفته باشد).
- `declare_fault` دوباره `kill_power_stage()` را صدا می‌زند (همان emergencyها + `io_buzz(false)` + `control_freeze`) و `s_fault` را می‌نویسد.
- سپس شمارندهٔ retry (بخش ۹.۴) و اگر lockout نباشد **همان تیک** `protect_pulse_reset_latch()`.

ماشین حالت اگر `protect_tick_1ms` مقدار true برگرداند به `go_fault()` می‌رود.

### ۹.۲ پالس ریست لاتچ

`protect_pulse_reset_latch`: `io_reset_c_err(true)`، `bsp_delay_us(PROTECT_LATCH_RESET_US)` با پیش‌فرض ۲۰۰µs (حلقهٔ کالیبره‌شده حدود ۴ سیکل در هر دور در ۴۸ مگاهرتز)، سپس پایه پایین، پاک کردن پرچم EXTI5، و `s_oc_irq=false`. هرگز از ISR صدا زده نمی‌شود.

صدا زده می‌شود از:

- `protect_tick_1ms` بلافاصله پس از خطای جدید، اگر هنوز به `FAULT_LOCKOUT` نرسیده باشد.
- `protect_try_clear_for_retry` اگر هنگام تلاشِ retry هنوز `io_err_current_raw()` بالا باشد (یک پالس دیگر؛ اگر بعد از پالس هنوز بالا بود شکست می‌خورد).
- `protect_clear_on_line` هنگام ورود به LINE (lockout نرم‌افزاری هم همان‌جا صفر می‌شود).

### ۹.۳ آستانه‌های نرم‌افزاری

تابع `software_trips` فقط وقتی `inverter_should_run` است (یعنی SOFTSTART یا BACKUP) چیزی برمی‌گرداند. در LINE/STANDBY این تریپ‌ها علیه بودجهٔ retry شمارش نمی‌شوند؛ استارت همچنان با `protect_inputs_ok_for_start()` بسته می‌ماند. ترتیب بررسی در کد:

| خطا | شرط | توضیح |
|---|---|---|
| `FAULT_OVERTEMP` | `ntc <= NTC_TRIP_ADC` (۸۰۰) | ADC کمتر = گرم‌تر. حدود ۶۸°C برای فرض B=۳۹۵۰، باید روی میز معادل شود |
| `FAULT_VBAT_OV` | `vbat >= VBAT_OV_MV` (۱۵۰۰۰mV) | |
| `FAULT_VBAT_UV` | `vbat < VBAT_UV_MV` (۱۰۵۰۰mV) | |
| `FAULT_VBUS_OV` | `vbus >= VBUS_OV_MV` (**۳۶۰۰۰۰**mV) | |
| `FAULT_VBUS_UV` | `s_bus_was_up && vbus < VBUS_UV_RUN_MV` (۲۵۰۰۰۰mV) | |
| `FAULT_OVERCURRENT` نرم‌افزاری | `iout >= IOUT_MAX_MA + 200` (۲۰۰۰mA) | جدا از لاتچ سخت‌افزاری |

`s_bus_was_up` وقتی باس به `VBUS_UV_RUN_MV + 30000` یعنی **۲۸۰ ولت** رسید true می‌شود (ماکروی جدا به نام CLEAR ندارد). با `protect_init` / `protect_clear_on_line` / `protect_try_clear_for_retry` صفر می‌شود. این مانع تریپ UV در حین سافت‌استارت سالم است (باگ ممیزی‌شده).

`protect_inputs_ok_for_start` برای اجازهٔ استارت/retry: نباید lockout یا `s_fault` یا `s_oc_irq` یا PB5 بالا باشد؛ NTC باید **گرم‌تر از** `NTC_RECOVER_ADC` نباشد یعنی `ntc > 1000`؛ باتری در `[VBAT_UV_RECOVER_MV, VBAT_OV_MV)` یعنی ۱۱.۵ تا ۱۵ ولت.

### ۹.۴ Retry و Lockout

پنجره و شمارنده در `protect_tick_1ms` (نه در ISR):

- `s_window_ms` هر تیک کم می‌شود؛ وقتی به صفر برسد `s_retries = 0`.
- با هر `new_fault`: `s_retries++` و `s_window_ms = PROTECT_RETRY_WINDOW_MS` (۳۰s).
- اگر `s_retries >= PROTECT_RETRY_MAX` (۳): `s_lockout=true`، `s_pending_retry=false`، `s_fault=FAULT_LOCKOUT`. پالس CLR در این شاخه زده نمی‌شود.
- وگرنه: `s_pending_retry=true`، `s_retry_wait_ms = PROTECT_RETRY_DELAY_MS` (**۱۵۰۰ms**)، و پالس CLR.

یعنی **سه خطا در یک پنجرهٔ ۳۰ ثانیه‌ای** قفل می‌کند. تأخیر بین تلاش‌ها ۱.۵ ثانیه است. `protect_try_clear_for_retry` فقط وقتی `s_pending_retry` و `s_retry_wait_ms==0` و نه lockout، در صورت لزوم یک CLR دیگر، سپس `s_fault=FAULT_NONE` و `s_bus_was_up=false`.

`protect_is_latched()` دقیقاً همان `s_lockout` را برمی‌گرداند، نه هر خطا. Lockout با برگشت برق (`protect_clear_on_line` در `go_line`) یا ریست سخت‌افزاری باز می‌شود، نه فقط با گذشت زمان.

### ۹.۵ رفتار HardFault / NMI

هر دو در `stm32f0xx_it.c`: `bsp_force_outputs_safe()` سپس `while(1)`. این تابع پایه‌های قدرت را GPIO-LOW می‌کند، TIM1/TIM3/TIM14 را کامل می‌بندد، DMA1 Ch1 و ADC و USART را می‌ایستاند، `POWER_EN` را **روشن نگه می‌دارد**. از آن حلقه برنمی‌گردد؛ IWDG ریست می‌کند. اگر خودِ HardFault از خرابی پشته باشد هم تلاش GPIO انجام می‌شود ولی تضمینی نیست.

---

## ۱۰) `config.h`: هر پارامتر قابل تنظیم

همه چیز در `Inc/config.h` است. نام‌ها و مقادیر **عیناً همان ماکروهای فایل** هستند.

### ۱۰.۱ کلاک و فرکانس‌ها

| ماکرو | مقدار فعلی | توضیح و بازهٔ پیشنهادی |
|---|---|---|
| `SYSCLK_HZ` | ۴۸۰۰۰۰۰۰ | با PLL فعلی قفل است؛ عوض کردنش یعنی بازنویسی `bsp_clock_init` و همهٔ ARR |
| `PUSHPULL_FREQ_HZ` | ۲۵۰۰۰ | با EI33 هماهنگ؛ ۱۵–۴۰kHz معمول است. حتماً `PUSHPULL_ARR` (خودکار از SYSCLK/FREQ-1) و سقف duty را برای dead-time دوباره حساب کنید |
| `PUSHPULL_ARR` | عبارت: `SYSCLK/FREQ - 1` = ۱۹۱۹ | دستکاری دستی نکنید مگر SYSCLK جدا شود |
| `PUSHPULL_DUTY_MAX_Q15` | ۱۵۴۰۰ | ≈۰.۴۷. بالاتر از حدود ۰.۴۸ فاصلهٔ هر دو-خاموش را از ~۱µs کمتر می‌کند. پایین‌تر = سقف ولتاژ/توان کمتر |
| `PUSHPULL_DUTY_MIN_Q15` | ۰ | فعلاً در حلقه استفادهٔ مستقلی ندارد |
| `PUSHPULL_SOFTSTART_MS` | ۴۰۰ | با `VBUS_SOFTSTART_MV_PER_MS` هماهنگ است؛ SM برای وصل رله از آن به‌علاوهٔ `LINE_TRANSFER_DELAY_MS` استفاده می‌کند |
| `SPWM_FREQ_HZ` | ۴۰۰۰۰ | حامل. اگر عوض شد `SPWM_ARR` و `SPWM_SAMPLES_PER_CYCLE` و LUT باید با `MAINS_FREQ_HZ` جور شوند |
| `SPWM_ARR` | عبارت = ۱۱۹۹ | |
| `MAINS_FREQ_HZ` | ۵۰ | |
| `SPWM_SAMPLES_PER_CYCLE` | عبارت = ۸۰۰ | LUT ربع‌موج باید `SAMPLES/4` نقطه داشته باشد |
| `SPWM_DUTY_MAX_Q15` | ۳۱۱۲۹ | ≈۰.۹۵. به ۱.۰ نزدیک نشوید (بوت‌استرپ IR2104) |
| `UNFOLDER_DEADTIME_SAMPLES` | ۱۲ | ۳۰۰µs. خیلی کم: اعوجاج و shoot-through در عبور صفر. خیلی زیاد: تخت شدن حوالی صفر |
| `UNFOLDER_A_IS_POSITIVE` | ۱ | اگر خروجی وارونه است ۰ کنید |

### ۱۰.۲ حلقه و سافت‌استارت

| ماکرو | فعلی | نکته |
|---|---|---|
| `VBUS_REF_MV` | ۳۲۰۰۰۰ | هدف باس. با نسبت ترانس و duty سقف باید سازگار باشد |
| `VBUS_SOFTSTART_MV_PER_MS` | ۸۰۰ | ۴۰۰ms تا ۳۲۰ ولت. خیلی تند: جریان هجومی هسته/خازن |
| `VBUS_KP_Q8` / `VBUS_KI_Q8` | ۴۰ / ۸ | شروع محافظه‌کارانه. نوسان باس → Kp را کم کنید. خطای ماندگار کند → کمی Ki، با احتیاط بادکردگی. انتگرال در مقیاس ×۲۵۶ است |
| `VBUS_INTEGRAL_MAX_Q15` | `PUSHPULL_DUTY_MAX_Q15 * 256` | سقف `s_integ`؛ عوض کردن جدا از سقف duty معمولاً لازم نیست |
| `VBUS_FF_NOM_MV` | ۳۲۰۰۰۰ | در این ولتاژ دامنه = `SPWM_DUTY_MAX_Q15` |
| `VBUS_FF_MIN_MV` | ۲۰۰۰۰۰ | زیر این، دامنه صفر و مقسوم‌علیه feedforward استفاده نمی‌شود |
| `IOUT_FOLDBACK_MA` / `IOUT_MAX_MA` | ۱۴۰۰ / ۱۸۰۰ | با فرض بهره ۱. اگر بهرهٔ C_FB چیز دیگری است ابتدا `IOUT_NUM`/`IOUT_DEN` را درست کنید |
| `VBAT_NUM`/`DEN`, `VBUS_NUM`/`DEN`, `IOUT_NUM`/`DEN` | طبق بخش ۵.۴ | فقط وقتی تقسیم‌کننده عوض شد |

### ۱۰.۳ حفاظت و باتری / دما

| ماکرو | فعلی | نکته |
|---|---|---|
| `VBUS_OV_MV` | **۳۶۰۰۰۰** | باید زیر ولتاژ مجاز خازن/MOSFET SPWM و بالای ریپل عادی باشد |
| `VBUS_UV_RUN_MV` | ۲۵۰۰۰۰ | مسلح شدن UV در کد با `+ 30000` (۲۸۰ ولت) است |
| `VBAT_UV_MV` / `VBAT_UV_RECOVER_MV` / `VBAT_OV_MV` | ۱۰۵۰۰ / ۱۱۵۰۰ / ۱۵۰۰۰ | سرب-اسید ۱۲ ولت؛ استارت فقط با بازیابی ۱۱.۵ ولت |
| `NTC_TRIP_ADC` / `NTC_RECOVER_ADC` | ۸۰۰ / ۱۰۰۰ | باید با دمای واقعی معادل شود (فرض B=۳۹۵۰ در کامنت) |
| `NTC_FAN_ON_ADC` / `NTC_FAN_OFF_ADC` | ۱۶۰۰ / ۱۸۰۰ | پسماند؛ ON باید کوچکتر از OFF باشد |
| `PROTECT_RETRY_MAX` | ۳ | |
| `PROTECT_RETRY_WINDOW_MS` | ۳۰۰۰۰ | |
| `PROTECT_RETRY_DELAY_MS` | **۱۵۰۰** | |
| `PROTECT_LATCH_RESET_US` | ۲۰۰ | اگر لاتچ سخت‌افزاری پالس پهن‌تری خواست زیادش کنید |
| `IWDG_RELOAD` | ۱۲۵۰ | ≈۲s نوعی |

### ۱۰.۴ خط، تله‌متری، LED، قطبیت‌ها، بازر

| ماکرو | فعلی | نکته |
|---|---|---|
| `LINE_DEBOUNCE_MS` | ۳۰ | ضد bounce اپتو |
| `LINE_TRANSFER_DELAY_MS` | ۲۰ | تأخیر اضافه بعد از پایان ۴۰۰ms سافت‌استارت قبل از رله |
| `TELEMETRY_PERIOD_MS` | ۲۰۰ | |
| `UART_BAUD` | ۱۱۵۲۰۰ | |
| `MEAS_IIR_SHIFT` | ۳ | ۲=سریع‌تر/نویزی‌تر، ۴=آهسته‌تر |
| `LED_LINE_PERIOD_MS` / `LED_BACKUP_PERIOD_MS` / `LED_FAULT_PERIOD_MS` | ۱۰۰۰ / ۲۰۰ / ۸۰ | دورهٔ توگل |
| `SYSTICK_HZ` | ۱۰۰۰ | |
| `IRQ_PRIO_EXTI` / `_SPWM` / `_ADC` / `_SYSTICK` / `_UART` | ۰ / ۱ / ۲ / ۳ / ۳ | |
| `BUZZ_ENABLED` | **۰** | روشن نکنید مگر پیوستگی `PIN_BUZZ` (پیش‌فرض PA15) تأیید شود |
| `PIN_BUZZ` | GPIOA pin 15 | کاندید تأییدنشده |
| `POWER_EN_ACTIVE_HIGH` | ۱ | **فرض**؛ اگر ریل با ۱ می‌میرد فوری ۰ کنید |
| `RLY_C_ACTIVE_HIGH` | ۱ | تأییدشده |
| `RESET_C_ERR_ACTIVE_HIGH` | ۱ | تأییدشده |
| `OPTO_FB_HIGH_MEANS_MAINS` | ۱ | **فرض** |
| `CF1_HIGH_ALLOWS_INVERTER` | ۱ | **فرض** برای ۱CF |
| `ERR_CURRENT_ACTIVE_HIGH` | ۱ | |
| `LED_ACTIVE_HIGH` / `BUZZ_ACTIVE_HIGH` | ۱ | |
| `PWM_A_OUTPUT_POLARITY_INVERT` / `PWM_B_...` | ۰ | اگر گیت معکوس است |

ماکروهایی مثل `INIT_SETTLE_MS` یا `SOFTSTART_TO_BACKUP_MIN_MS` یا `FAN_ON_ADC` یا `AMP_FF_BASE_Q15` در کد **وجود ندارند**؛ معادل‌شان اعداد ثابت (۵۰ms در INIT، ۸۰ms قبل از استارت SPWM، ۴۲۰ms محاسبه‌شده برای رله) یا ماکروهای بالا هستند.

### ۱۰.۵ تغییرات رایج

- **ولتاژ باس دیگر:** `VBUS_REF_MV` و متناسب `VBUS_FF_NOM_MV`، `VBUS_OV_MV`، `VBUS_UV_RUN_MV`، `VBUS_FF_MIN_MV` و زمان سافت‌استارت را با هم ببینید. شرط استارت SPWM در SM برابر `VBUS_REF_MV - 25000` است (عدد ۲۵۰۰۰ ثابت است).
- **فرکانس پوش‌پول:** `PUSHPULL_FREQ_HZ` (ARR خودکار است) و سقف duty (dead-time بر حسب شمارش عوض می‌شود).
- **حامل SPWM:** بخش ۱۱.
- **حساسیت جریان:** `IOUT_NUM`/`IOUT_DEN` در همین فایل، نه در `measure.c`.
- **خاموش کردن تله‌متری:** `TELEMETRY_PERIOD_MS` را بزرگ کنید؛ بنر ابتدایی در `uart_telemetry_tick_1ms` جداگانه است.

---

## ۱۱) چگونه گسترش دهیم

### ۱۱.۱ فیدبک ولتاژ AC

الان هیچ کانال ADC برای خروجی سینوس نیست. برای افزودن:

1. یک نت فیلترشده (مثلاً بعد از یکسوسازی یا تقسیم مقاومتی AC با آفست) به یک پایهٔ ADC آزاد وصل کنید. پایه‌های آزاد واقعی کم‌اند: PA2 و PB1 در شماتیک به‌عنوان NC آنالوگ فرض شده‌اند — قبل از استفاده پیوستگی را چک کنید. STM32F030K6 کانال ADC روی PA2 = IN2 دارد.
2. کانال را در `adc_dma_init` به bitmask اضافه کنید. **ترتیب DMA همان شمارهٔ کانال است**؛ enum `adc_idx` و اندازهٔ `s_raw[4]` باید با ترتیب صعودی کانال‌ها بازنویسی شود (الان 0,1,3,5). اگر IN2 را اضافه کنید ترتیب می‌شود 0,1,2,3,5 و همهٔ ایندکس‌های بعد از IN2 یک پله جابه‌جا می‌شوند.
3. در `measure.c` مقیاس تقسیم‌کننده و احتمالاً یک تخمین RMS (میانگین مربع روی سیکل، همگام با `spwm_index()`) اضافه کنید.
4. در `control.c` به‌جای یا در کنار feedforward، یک حلقهٔ آهسته‌تر روی `amp` بگذارید (مثلاً هر ۲۰ms) با سقف `SPWM_DUTY_MAX_Q15`. PI باس را با این حلقه قاطی نکنید؛ پهنای باندها را جدا نگه دارید.
5. تله‌متری: فیلد جدید در `emit_line`.

بدون حسگر سخت‌افزاری، «فیدبک نرم‌افزاری» معنی ندارد.

### ۱۱.۲ بازر یا LED اضافه

- **LED موجود (PA9):** الگو در `led_tick` است. می‌توانید دوره یا حالت LOCKOUT (روشن ثابت) را عوض کنید.
- **بازر:** `io_buzz()` آماده است اما پشت `BUZZ_ENABLED` است. تا وقتی مشخص نشود BUZZ واقعاً به کدام پایه رفته، آن را ۱ نکنید (خطر اتصال به PWM_A). مسیر پیشنهادی پس از تأیید: `PIN_BUZZ` را به همان پایه بدهید، در `bsp_gpio_init` خروجی است، و مثلاً در `ST_FAULT` با تیک ۱ms تن نرم‌افزاری بسازید. برای تن تمیز بهتر است از تایمری که درگیر TIM1/3/14 نیست استفاده کنید — روی این قطعه تایمر آزاد کمیاب است. ساده‌ترین راه همان GPIO توگل در تیک است.

### ۱۱.۳ تغییر فرکانس‌ها

**پوش‌پول:** فقط `PUSHPULL_FREQ_HZ` را عوض کنید؛ `PUSHPULL_ARR` عبارت است. CNT فاز ۱۸۰ درجه برابر `(ARR+1)/2` از روی ARR حساب می‌شود. سقف duty را طوری انتخاب کنید که فاصلهٔ هر دو-خاموش ≥ حدود ۱µs بماند:

\[
t_\mathrm{dead} = \bigl((ARR+1) - 2\cdot\mathrm{CCR}_{max}\bigr)/f_\mathrm{TIM},\quad
\mathrm{CCR}_{max} = \mathrm{duty\_max\_Q15}\times(ARR+1)/32768.
\]

**SPWM / ۵۰Hz:** باید `SPWM_FREQ_HZ % MAINS_FREQ_HZ == 0` بماند. تعداد نمونه = `SPWM_FREQ_HZ/MAINS_FREQ_HZ`. طول LUT = نمونه/۴. آرایهٔ `sine_lut_q15` در `sine_lut.h` را دوباره بسازید (مثلاً `round(32767*sin(pi/2 * i/(N-1)))` برای i=0..N-1). پنجرهٔ آنفولدر اگر بخواهید همان ۳۰۰µs بماند: `samples = 300e-6 * SPWM_FREQ_HZ`.

هر دو تایمر از همان ۴۸ مگاهرتز می‌خورند؛ پیش‌تقسیم تایمر در کد صفر است. اگر SYSCLK را عوض کنید همه چیز مقیاس می‌شود.

### ۱۱.۴ خطای جدید

1. مقدار به `fault_id_t` در `protect.h` اضافه کنید و رشته را در `protect_fault_name` بگذارید.
2. شرط را در `software_trips` (یا اگر خیلی فوری است در یک EXTI جدا با اولویت مشخص) بگذارید و از همان مسیر `declare_fault` بروید تا retry شمرده شود.
3. تصمیم بگیرید آیا فقط وقتی `inverter_should_run` فعال باشد.
4. در صورت نیاز `protect_inputs_ok_for_start` / `protect_try_clear_for_retry` را برای شرط آزادسازی به‌روز کنید.
5. نیازی به تغییر SM نیست؛ هر `new_fault` همان مسیر `go_fault` را می‌رود مگر بخواهید استثنای خاصی بسازید.

### ۱۱.۵ فرمان UART RX

الان RX سخت‌افزاری روی برد به USART1 وصل نیست (PB7 = `RESET_C_ERR`). گزینه‌ها:

- سیم‌کشی جدید به یک پایه با AF USART1_RX (در F030K6، USART1_RX پیش‌فرض PA10 است که **OPTO_FB** است، یا remap به PA15/PB7 که هر دو مشغول/مشکوک‌اند). بدون تغییر سخت‌افزار، RX practically جای خالی ندارد.
- اگر پایه آزاد شد: در `uart_init` RX را فعال کنید، RXNEIE با همان اولویت ۳ یا پایین‌تر از TIM14، یک بافر خط، و یک پارسر ساده در thread (نه در ISR). هرگز از UART فرمان استارت اینورتر بدون همان شرط‌های SM ندهید.
- راه‌حل بدون سیم جدید: همان تله‌متری TX و تغییر پارامتر با ری‌کامپایل — برای توسعه روی میز کافی است.

---

## ۱۲) راه‌اندازی روی میز و اشکال‌زدایی

ترتیب پیشنهادی؛ توان کامل را تا وقتی مرحلهٔ قبلی تمیز نیست اعمال نکنید. مراحل اولیه با `README.md` پروژه همخوان است.

1. **بدون ترانس، بدون باس، فقط MCU 3.3V.** SWD وصل، برنامه از Keil (`MDK-ARM/UPS_Firmware.uvprojx`، Device STM32F030K6Tx، AC6) یا `make` و فلش. بعد از ریست: PA6، PA8، PA4، PB3، PB4، PA12 باید ساکت و پایین باشند. PB0 (`POWER_EN`) باید مطابق فرض بالا باشد. UART 115200 8N1 روی PB6: بنر و خطوط ۲۰۰ms. `st=` ابتدا `INIT` بعد معمولاً `STANDBY` یا `LINE` بسته به OPTO و ۱CF.
2. **تله‌متری را بخوانید.** `vbat` را با ولت‌متر مقایسه کنید (مقیاس ۴۷k/2.2k). `ntc` در دمای محیط باید خیلی بالاتر از ۸۰۰ باشد (اغلب چند هزار؛ فن حدود ۱۶۰۰). `vbus` نزدیک صفر. `mains` و `cf` باید با واقعیت ورودی‌ها بخوانند؛ اگر برعکس‌اند `OPTO_FB_HIGH_MEANS_MAINS` یا `CF1_HIGH_ALLOWS_INVERTER` غلط است — همین‌جا و قبل از روشن کردن قدرت درستش کنید.
3. **اسکوپ روی PWM_A و PWM_B، هنوز بدون تغذیهٔ قدرت / یا با جریان محدود و بدون بار.** اجباراً وارد بک‌آپ نشوید مگر ۱CF و قطع OPTO را آگاهانه شبیه‌سازی کنید. وقتی پوش‌پول استارت شد: ۲۵kHz، دو فاز ۱۸۰ درجه، عرض پالس ابتدا کم و سقف کمتر از نیمی از دوره، فاصلهٔ هر دو-خاموش حدود ۱.۲µs. اگر دو پالس هم‌پوشانی دارند **فوراً قطع کنید**.
4. **SPWM روی PA4:** ۴۰kHz، پاکت سینوسی ۵۰Hz، duty اوج حدود ۰.۹۵ در باس نامی. PB4/PB3 باید هر نیم‌سیکل عوض شوند و حوالی صفر هر دو حداقل ~۳۰۰µs پایین بمانند.
5. **پالس ریست لاتچ:** عمداً PB5 را بالا ببرید (یا مدار خطا را تحریک کنید): PWMها باید فوری پایین بروند، در تله‌متری `fault=OC`، و تقریباً همان تیک یک پالس ~۲۰۰µs روی PB7 (CLR پس از اعلام خطا، نه فقط موقع retry). بعد از ۱.۵s در صورت اجازه، SM دوباره soft-start می‌کند.
6. **باس با جریان محدود.** `vbus` باید به سمت ۳۲۰۰۰۰ برود بدون overrun به ۳۶۰۰۰۰. اگر PI نوسان دارد `VBUS_KP_Q8` را کم کنید. رله بعد از ۴۲۰ms از شروع SOFTSTART و فقط وقتی باس به ≥۲۹۵ ولت رسیده باشد وصل می‌شود.
7. IWDG: در دیباگ halt نباید ریست شوید. اگر عمداً حلقه را ببندید، حدود ۲s بعد ریست و دوباره بنر UART.

### ۱۲.۱ نشانه‌های رایج

| نشانه | احتمال اول |
|---|---|
| هیچ بنر UART | کلاک/باود، PB6، یا کد به `main` نرسیده (HardFault در init) |
| `vbat` یا `vbus` چند برابر غلط | تقسیم‌کننده، ایندکس ADC (ترتیب کانال)، یا VDDA |
| `vbus` در سافت‌استارت به ۳۲۰ نمی‌رسد و duty سقف است | نسبت ترانس، باتری ضعیف، یا قطبیت/اتصالات گیت |
| بلافاصله `fault=VBUS_UV` | این باگ قبلی با `s_bus_was_up` (آستانهٔ ۲۸۰ ولت) رفع شده؛ اگر هنوز می‌بینید باس واقعاً بعد از رسیدن به ۲۸۰ ولت افتاده |
| بلافاصله `fault=OC` | لاتچ از قبل set، نویز روی PB5، جریان واقعی، یا مسیر نرم‌افزاری ۲۰۰۰mA. ببینید پالس CLR روی PB7 آمده یا نه |
| shoot-through روی پوش‌پول | ARR/duty اشتباه، فاز CNT بعد از UG صفر مانده، یا قطبیت معکوس گیت |
| خروجی AC وارونه | `UNFOLDER_A_IS_POSITIVE` را عوض کنید |
| رله در LINE می‌چسبد | قطبیت RLY یا باگ منطقی — `go_line` باید رله را قطع کند |
| ریل ۳.۳ ولت در LINE می‌میرد | فرض `POWER_EN` برعکس است |
| باس هست ولی سینوس نیست | دامنه به‌خاطر شرط ۲۰ ولت یا `VBUS_FF_MIN_MV` / نصف مرجع صفر مانده؛ یا باس هنوز به ۲۹۵ ولت نرسیده؛ یا `1CF` وسط کار افتاده |
| ریست دوره‌ای حدود ۲s | IWDG؛ حلقهٔ ۱ms گیر کرده یا ISR برنمی‌گردد |
| `st=LOCKOUT` و LED روشن ثابت | سه خطا در ۳۰s؛ با برگشت برق یا NRST خارج شوید |
| کیوت در Keil ولی گنو لینک می‌شود | `syscalls.c` را به uvprojx اضافه نکنید؛ تعریفهای `STM32F030x6` و `USE_FULL_LL_DRIVER` را چک کنید |

---

## ۱۳) محدودیت‌ها و فرض‌های شناخته‌شده (از `REVIEW.md`)

این‌ها محدودیت طراحی فعلی‌اند، نه کار نیمه‌تمام تصادفی. جزئیات ممیزی در `firmware/REVIEW.md` (بخش Remaining hardware-dependent risks).

- **فیدبک ولتاژ خروجی AC وجود ندارد.** تنظیم RMS فقط با feedforward (`VBUS_FF_NOM_MV` / `Vmeas`) است؛ در باس نامی دامنه به `SPWM_DUTY_MAX_Q15` می‌رسد. قطبیت آنفولدر را باید با اسکوپ در اجرای اول دید.
- **بهرهٔ مسیر C_FB برابر ۱ فرض شده** (شنت ۰.۱ اهم از فیلتر ۱k/1nF به PA0). اگر تقویت‌کنندهٔ اعلام‌نشده در مسیر باشد، `IOUT_NUM` و foldback و تریپ ۲۰۰۰mA غلط‌اند.
- **`POWER_EN` اکتیو-های فرض شده** و در LINE روشن می‌ماند.
- **قطبیت `OPTO_FB` و `1CF` و آنفولدر فرض شده** (`OPTO_FB_HIGH_MEANS_MAINS`، `CF1_HIGH_ALLOWS_INVERTER`).
- **پایه ۱۲ در شماتیک نزدیک MCU هم BUZZ و هم PWM_A برچسب خورده.** بازر در نرم‌افزار غیرفعال است (`BUZZ_ENABLED=0`). PA15 فقط کاندید تأییدنشده است.
- **پیوستگی PWM_A=PA6 باید روی برد تأیید شود.**
- **گیت پوش‌پول:** PWM_B به HIN و PWM_A از طریق T3 به LIN. ماکروهای invert در `config.h` هستند اما باید با اسکوپ روی GA/GB تمام شود.
- **`/SD` در IR2104 طبقهٔ سینوس به +5G سخت است.** خاموشی ایمن فقط با پایین کشیدن PWM (GPIO سپس تایمر) است. مسیر EXTI باید روی اسکوپ دیده شود.
- **پنجرهٔ Hi-Z** از ریست (NRST یا IWDG) تا `bsp_gpio_init`: ایمنی به پول‌دان گیت سخت‌افزاری وابسته است.
- **شارژر DK912 از MCU کنترل نمی‌شود** و پین‌اوت آی‌سی روی شماتیک همچنان مشکوک است؛ این فرمور آن را «درست» نمی‌کند.
- **Q5–Q8 در شماتیک نهایی هنوز IRF1404 (40V)** هستند؛ این ریسک سخت‌افزاری است نه باگ نرم‌افزار.
- **ضرایب PI، آستانهٔ NTC (فرض B=۳۹۵۰)، foldback و مرجع ۳۲۰ ولت نیاز به تنظیم روی میز دارند.**
- **ترایاک/مسیر موازی‌سازی با برق شهر وجود ندارد و نباید اضافه شود** مگر حسگر ولتاژ/فاز AC اضافه شود. در LINE MCU اینورتر را روشن نمی‌کند.
- **USART فقط TX است؛ فرمان RX ندارد.**
- **ADC با تایمر SPWM همگام نیست** (نمونهٔ پیوسته). برای حلقهٔ ۱ms کافی است؛ برای کنترل لحظه‌ای جریان حامل کافی نیست.
- **Flash/RAM پس از ممیزی (بیلد گنو):** حدود ۱۰۱۵۰ بایت متن+داده از ۳۲۷۶۸ (۳۱٪) و حدود ۳۴۸ بایت استاتیک + ۵۱۲ استک رزرو از ۴۰۹۶.

وقتی فرضی را روی سخت‌افزار ثابت کردید، همان را در `config.h` و یک خط در `REVIEW.md` به‌روز کنید تا این راهنما گمراه‌کننده نشود.

---

## پیوست A — ساخت و فلش

**گنو:** از ریشهٔ `firmware/` دستور `make` (ابزار `arm-none-eabi-gcc`). خروجی در `build/ups_firmware.elf/.hex/.bin`.

**Keil uVision 5:** `MDK-ARM/UPS_Firmware.uvprojx` را باز کنید. Pack `Keil::STM32F0xx_DFP`، کامپایلر ARM Compiler 6 (armclang)، تعریفهای `STM32F030x6` و `USE_FULL_LL_DRIVER`، فلش الگوریتم STM32F0xx_32.FLM، دیباگر ST-Link. خروجی پیش‌فرض `MDK-ARM/Objects/ups_firmware.hex`.

هر دو باید روی همین سورس `Src/` و `Inc/` بمانند. ساختار GCC-only در سورس برنامه استفاده نشده است.

## پیوست B — نگاشت سریع «از کجا بخوانم»

| سؤال | فایل |
|---|---|
| این پایه چیست؟ / tunables | `Inc/config.h` |
| کلاک و IWDG و GPIO اولیه | `Src/bsp.c` |
| ترتیب روشن شدن سیستم | `Src/main.c` |
| چرا ۱۸۰ درجه و duty سقف | `Src/pwm_pushpull.c` |
| LUT و CCR | `Src/spwm.c`, `Inc/sine_lut.h` |
| عبور صفر آنفولدر | `Src/unfolder.c` |
| مقیاس ولت/آمپر | `Src/measure.c` + ماکروهای `*_NUM`/`*_DEN` |
| PI و دامنه | `Src/control.c` |
| EXTI، retry، آستانه‌ها | `Src/protect.c` |
| انتقال حالت، LED، فن، رله | `Src/state_machine.c` |
| یک خط UART | `Src/uart_tx.c` تابع `emit_line` |
| چه چیزی در ممیزی عوض شد | `REVIEW.md` |

— پایان راهنما —
