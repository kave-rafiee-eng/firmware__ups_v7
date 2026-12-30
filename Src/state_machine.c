#include "state_machine.h"
#include "config.h"
#include "io.h"
#include "line.h"
#include "protect.h"
#include "control.h"
#include "pwm_pushpull.h"
#include "spwm.h"
#include "unfolder.h"
#include "measure.h"

 ups_state_t s_state;          /* current UPS operating state */
 uint32_t    s_state_ms;       /* milliseconds spent in the current state */
static uint16_t    s_led_div;        /* milliseconds counted toward the next LED toggle */
static bool        s_fan_on;         /* fan output, latched by NTC hysteresis */
static bool        s_ss_inverter_on; /* soft-start substage: SPWM and unfolder started */
static uint16_t    s_buzz_ms;        /* milliseconds into the current chirp cycle */
static uint8_t     s_buzz_kind;      /* 0=off, 1=battery, 2=short circuit, 3=timeout */
static bool        s_cf_on;          /* debounced 1CF: true = board allowed to run */
static uint8_t     s_cf_cnt;         /* milliseconds 1CF has disagreed with s_cf_on */
static uint32_t    s_run_ms;         /* milliseconds the board has been running */
static bool        s_timeout_off;    /* 3-minute auto-off; wait until 1CF is cycled */

/* Switch to st and restart the time spent in that state. */
static void enter(ups_state_t st) /* st: state being entered; timers restart */
{
    s_state    = st;
    s_state_ms = 0;
    s_ss_inverter_on = false;
}

/* Stop SPWM, the unfolder, the push-pull stage, and open the relay. */
static void all_power_stage_off(void)
{
    spwm_stop();
    unfolder_stop();
    pwm_pp_stop();
    io_relay(false);
    io_buzz(false);
    control_freeze();
}

/* Mains mode: power stage off, faults cleared, POWER_EN stays on. */
static void go_line(void)
{
    all_power_stage_off();
    io_power_en(true);          /* keep the MCU rail alive */
    protect_clear_on_line();
    enter(ST_LINE);
}

/* Wait with the inverter off. Used when backup is not allowed. */
static void go_standby(void)
{
    all_power_stage_off();
    io_power_en(true);
    enter(ST_STANDBY);
}

/* Start the DC-bus converter from zero. SPWM stays off until the bus is up. */
static void go_softstart(void)
{
    all_power_stage_off();
    io_power_en(true);
    control_reset_and_softstart();
    pwm_pp_start();             /* bus first; SPWM stays off until Vbus is up */
    enter(ST_SOFTSTART);
}

/* Inverter is already running and the transfer relay has just closed. */
static void go_backup(void)
{
    enter(ST_BACKUP);
}

/* Safe outputs, then FAULT or LOCKOUT depending on the retry budget. */
static void go_fault(void)
{
    all_power_stage_off();
    io_power_en(true);
    enter(protect_is_latched() ? ST_LOCKOUT : ST_FAULT);
}

/* Cut the power stage, then release POWER_EN so the board rail can collapse. */
static void go_power_off(void)
{
    all_power_stage_off();
    io_fan(false);
    s_fan_on = false;
    io_buzz(false);
    io_led(false);
    io_power_en(false);
    enter(ST_OFF);
}

/* Debounce the 1CF on/off switch. A change must hold for CF1_DEBOUNCE_MS. */
static void cf_debounce_tick(void)
{
    bool raw = io_inverter_allowed(); /* instantaneous 1CF level */
    if (raw == s_cf_on) {
        s_cf_cnt = 0;
        return;
    }
    if (s_cf_cnt < 255u) {
        s_cf_cnt++;
    }
    if (s_cf_cnt >= CF1_DEBOUNCE_MS) {
        s_cf_on  = raw;
        s_cf_cnt = 0;
    }
}

/* True in the last BOARD_RUN_WARN_MS before the 3-minute auto-off. */
static bool run_timeout_warning(void)
{
    return (s_state != ST_OFF) &&
           (s_run_ms >= (BOARD_RUN_TIMEOUT_MS - BOARD_RUN_WARN_MS));
}

/* Blink the status LED at the rate of the current state. */
static void led_tick(void)
{
    uint16_t period; /* LED blink period for the current state, ms */
    switch (s_state) {
    case ST_LINE:      period = LED_LINE_PERIOD_MS;   break;
    case ST_STANDBY:   period = 2000u;                break;
    case ST_SOFTSTART: period = 400u;                 break;
    case ST_BACKUP:    period = LED_BACKUP_PERIOD_MS; break;
    case ST_FAULT:     period = LED_FAULT_PERIOD_MS;  break;
    case ST_LOCKOUT:   io_led(true); return;
    default:           period = 1000u;                break;
    }
    s_led_div++;
    if (s_led_div >= period) {
        s_led_div = 0;
        io_led_toggle();
    }
}

/* True when the filtered battery voltage is outside the trip window. */
static bool battery_voltage_bad(void)
{
    uint32_t vbat = measure_vbat_mv(); /* filtered battery voltage, mV */
    return (vbat < VBAT_UV_MV) || (vbat >= VBAT_OV_MV);
}

/* Last real fault, even after lockout overwrites protect_fault(). */
static fault_id_t alarm_fault(void)
{
    fault_id_t f = protect_fault(); /* current fault, or LOCKOUT */
    if (f == FAULT_LOCKOUT) {
        f = protect_fault_cause();
    }
    return f;
}

/* Chirps for timeout warning, battery voltage, and short circuit. */
static void buzz_tick(void)
{
    uint8_t kind = 0; /* 0=off, 1=battery, 2=short circuit, 3=timeout */

    if (s_state == ST_OFF) {
        io_buzz(false);
        s_buzz_ms   = 0;
        s_buzz_kind = 0;
        return;
    }

    if (run_timeout_warning()) {
        kind = 3;
    } else if (s_state != ST_LINE && s_state != ST_INIT) {
        fault_id_t f = alarm_fault();
        if (f == FAULT_OVERCURRENT) {
            kind = 2;
        } else if (f == FAULT_VBAT_UV || f == FAULT_VBAT_OV ||
                   battery_voltage_bad()) {
            kind = 1;
        }
    }

    if (kind == 0u) {
        io_buzz(false);
        s_buzz_ms   = 0;
        s_buzz_kind = 0;
        return;
    }

    if (kind != s_buzz_kind) {
        s_buzz_kind = kind;
        s_buzz_ms   = 0;
    }

    bool on = false; /* buzzer drive for this millisecond */
    if (kind == 1u) {
        /* Battery: two short chirps, then a long pause. */
        uint16_t second = (uint16_t)(BUZZ_CHIRP_MS + BUZZ_GAP_MS);
        if (s_buzz_ms < BUZZ_CHIRP_MS ||
            (s_buzz_ms >= second &&
             s_buzz_ms < (uint16_t)(second + BUZZ_CHIRP_MS))) {
            on = true;
        }
        s_buzz_ms++;
        if (s_buzz_ms >= (uint16_t)(second + BUZZ_CHIRP_MS + BUZZ_PAUSE_BAT_MS)) {
            s_buzz_ms = 0;
        }
    } else if (kind == 3u) {
        /* Timeout warning: two chirps (beep beep), then a short pause. */
        uint16_t second = (uint16_t)(BUZZ_TO_CHIRP_MS + BUZZ_TO_GAP_MS);
        if (s_buzz_ms < BUZZ_TO_CHIRP_MS ||
            (s_buzz_ms >= second &&
             s_buzz_ms < (uint16_t)(second + BUZZ_TO_CHIRP_MS))) {
            on = true;
        }
        s_buzz_ms++;
        if (s_buzz_ms >= (uint16_t)(second + BUZZ_TO_CHIRP_MS + BUZZ_PAUSE_TO_MS)) {
            s_buzz_ms = 0;
        }
    } else {
        /* Short circuit: three quicker chirps, then a pause. */
        uint16_t slot = (uint16_t)(BUZZ_OC_CHIRP_MS + BUZZ_OC_GAP_MS);
        if (s_buzz_ms < BUZZ_OC_CHIRP_MS ||
            (s_buzz_ms >= slot &&
             s_buzz_ms < (uint16_t)(slot + BUZZ_OC_CHIRP_MS)) ||
            (s_buzz_ms >= (uint16_t)(2u * slot) &&
             s_buzz_ms < (uint16_t)(2u * slot + BUZZ_OC_CHIRP_MS))) {
            on = true;
        }
        s_buzz_ms++;
        if (s_buzz_ms >= (uint16_t)(2u * slot + BUZZ_OC_CHIRP_MS + BUZZ_PAUSE_OC_MS)) {
            s_buzz_ms = 0;
        }
    }
    io_buzz(on);
}

/* Turn the fan on and off from the NTC reading, with hysteresis. */
static void fan_tick(void)
{
    uint16_t ntc = measure_ntc_raw(); /* filtered NTC ADC; lower means hotter */
    if (!s_fan_on && ntc <= NTC_FAN_ON_ADC) {
        s_fan_on = true;
    } else if (s_fan_on && ntc >= NTC_FAN_OFF_ADC) {
        s_fan_on = false;
    }
    io_fan(s_fan_on);
}

/* Start in ST_INIT with the power stage off and POWER_EN on. */
void sm_init(void)
{
    s_fan_on = false;
    s_led_div = 0;
    s_buzz_ms = 0;
    s_buzz_kind = 0;
    s_cf_on = io_inverter_allowed();
    s_cf_cnt = 0;
    s_run_ms = 0;
    s_timeout_off = false;
    io_power_en(true);
    all_power_stage_off();
    enter(ST_INIT);
}

/* One millisecond of the UPS state machine. */
void sm_tick_1ms(void)
{
    cf_debounce_tick();

    /* 1CF LOW: stop the inverter, then release POWER_EN so the board turns off. */
    if (!s_cf_on) {
        s_timeout_off = false;
        s_run_ms = 0;
        if (s_state != ST_OFF) {
            go_power_off();
        } else {
            io_power_en(false);
            io_buzz(false);
        }
        return;
    }

    /* Auto-off stays latched until 1CF is taken LOW and HIGH again. */
    if (s_timeout_off) {
        if (s_state != ST_OFF) {
            go_power_off();
        } else {
            io_power_en(false);
            io_buzz(false);
        }
        return;
    }

    /* 1CF came back HIGH after a power-off: hold the rail and start over. */
    if (s_state == ST_OFF) {
        io_power_en(true);
        s_run_ms = 0;
        s_led_div = 0;
        all_power_stage_off();
        enter(ST_INIT);
    }

    s_state_ms++;
    if (s_run_ms < 0xFFFFFFFFu) {
        s_run_ms++;
    }
    if (s_run_ms >= BOARD_RUN_TIMEOUT_MS) {
        s_timeout_off = true;
        go_power_off();
        return;
    }

    led_tick();
    fan_tick();

    const bool mains = line_mains_present(); /* debounced mains-present flag */
    const bool allow = s_cf_on; /* 1CF HIGH: board is on, inverter may run */
    const bool inverter_run = (s_state == ST_SOFTSTART || s_state == ST_BACKUP); /* protections that apply only while inverting */

    if (protect_tick_1ms(inverter_run)) {
        go_fault();
        buzz_tick();
        return;
    }
    if (protect_is_latched() && s_state != ST_LOCKOUT && s_state != ST_LINE) {
        go_fault();
        buzz_tick();
        return;
    }

    switch (s_state) {
    case ST_INIT:
        /* Let ADC / line debounce settle (~50 ms) before deciding. */
        if (s_state_ms < 50u) {
            break;
        }
				go_standby();
        if (mains) {
            go_line();
        } else if (allow && protect_inputs_ok_for_start()) {
            go_softstart();
        } else {
            go_standby();
        }
        break;

    case ST_LINE:
        /* MCU does nothing to the power stage; only monitors mains loss. */
        if (!mains) {
            if (allow && protect_inputs_ok_for_start()) {
                go_softstart();
            } else {
                go_standby();
            }
        }
        break;

    case ST_STANDBY:
        if (mains) {
            go_line();
        } else if (allow && protect_inputs_ok_for_start()) {
            go_softstart();
        }
        break;

    case ST_SOFTSTART:
        if (mains) {
            /* Never parallel the inverter with the mains. */
            go_line();
            break;
        }
        if (!allow) {
            go_standby();
            break;
        }
        control_tick_1ms(true);

        /* Start SPWM once the bus is near 320 V. If a weak battery cannot
         * reach that after the soft-start window, still start once the bus
         * is above the run UV threshold so the sine is not left off. */
        if (!s_ss_inverter_on && s_state_ms >= 80u) {
            uint32_t vbus_ss = measure_vbus_mv(); /* DC bus during soft-start, mV */
            bool bus_ready = (vbus_ss >= (VBUS_REF_MV - 25000u)); /* normal: near 295 V */
            if (!bus_ready &&
                s_state_ms >= PUSHPULL_SOFTSTART_MS &&
                vbus_ss >= VBUS_UV_RUN_MV) {
                bus_ready = true;
            }
            if (bus_ready) {
                unfolder_start();
                spwm_start();
                s_ss_inverter_on = true;
            }
        }
        /* Then close the transfer relay after a short delay. */
        if (s_ss_inverter_on &&
            s_state_ms >= (PUSHPULL_SOFTSTART_MS + LINE_TRANSFER_DELAY_MS)) {
            io_relay(true);
            go_backup();
        }
        break;

    case ST_BACKUP:
        if (mains) {
            go_line();
            break;
        }
        if (!allow) {
            go_standby();
            break;
        }
        control_tick_1ms(true);
        break;

    case ST_FAULT:
        if (mains) {
            go_line();
            break;
        }
        if (protect_try_clear_for_retry() &&
            allow && protect_inputs_ok_for_start()) {
            go_softstart();
        } else if (protect_is_latched()) {
            enter(ST_LOCKOUT);
        }
        break;

    case ST_LOCKOUT:
        /* Stay safe until mains returns (clears the window) or a hardware reset. */
        if (mains) {
            go_line();
        }
        break;

    case ST_OFF:
        /* Held off until 1CF is HIGH and the timeout latch is clear. */
        io_power_en(false);
        break;

    default:
        go_standby();
        break;
    }

    buzz_tick();
}

/* Current UPS operating state. */
ups_state_t sm_state(void)
{
    return s_state;
}

/* Short state name for the UART telemetry line. */
const char *sm_state_name(ups_state_t s) /* s: state to print on the telemetry line */
{
    switch (s) {
    case ST_INIT:      return "INIT";
    case ST_LINE:      return "LINE";
    case ST_STANDBY:   return "STANDBY";
    case ST_SOFTSTART: return "SOFTSTART";
    case ST_BACKUP:    return "BACKUP";
    case ST_FAULT:     return "FAULT";
    case ST_LOCKOUT:   return "LOCKOUT";
    case ST_OFF:       return "OFF";
    default:           return "?";
    }
}
