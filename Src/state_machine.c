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

static ups_state_t s_state;          /* current UPS operating state */
static uint32_t    s_state_ms;       /* milliseconds spent in the current state */
static uint16_t    s_led_div;        /* milliseconds counted toward the next LED toggle */
static bool        s_fan_on;         /* fan output, latched by NTC hysteresis */
static bool        s_ss_inverter_on; /* soft-start substage: SPWM and unfolder started */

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
    io_power_en(true);
    all_power_stage_off();
    enter(ST_INIT);
}

/* One millisecond of the UPS state machine. */
void sm_tick_1ms(void)
{
    s_state_ms++;
    led_tick();
    fan_tick();

    const bool mains = line_mains_present(); /* debounced mains-present flag */
    const bool allow = io_inverter_allowed(); /* 1CF says the backup inverter may run */
    const bool inverter_run = (s_state == ST_SOFTSTART || s_state == ST_BACKUP); /* protections that apply only while inverting */

    if (protect_tick_1ms(inverter_run)) {
        go_fault();
        return;
    }
    if (protect_is_latched() && s_state != ST_LOCKOUT && s_state != ST_LINE) {
        go_fault();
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

        /* Once Vbus is close to the reference, start SPWM + unfolder. */
        if (!s_ss_inverter_on &&
            measure_vbus_mv() >= (VBUS_REF_MV - 25000u) &&
            s_state_ms >= 80u) {
            unfolder_start();
            spwm_start();
            s_ss_inverter_on = true;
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

    default:
        go_standby();
        break;
    }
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
    default:           return "?";
    }
}
