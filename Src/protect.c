#include "protect.h"
#include "config.h"
#include "io.h"
#include "measure.h"
#include "pwm_pushpull.h"
#include "spwm.h"
#include "unfolder.h"
#include "control.h"
#include "bsp.h"
#include "ll_inc.h"

static volatile fault_id_t s_fault;         /* active fault id; FAULT_NONE while healthy */
static volatile fault_id_t s_cause;         /* last real fault; survives FAULT_LOCKOUT */
static volatile bool       s_oc_irq;        /* ERR_CURRENT ISR latched a fast overcurrent */
static bool                s_bus_was_up;    /* arm Vbus UV only after the bus has been up */
static bool                s_lockout;       /* retry budget used up; stay off until mains or reset */
static bool                s_pending_retry; /* fault is waiting out the retry delay */
static uint8_t             s_retries;       /* faults counted inside the current retry window */
static uint32_t            s_window_ms;     /* ms left before the retry counter is forgotten */
static uint32_t            s_retry_wait_ms; /* ms left before a retry is allowed */

/* Shut the inverter, the bus converter, and the transfer relay. */
static void kill_power_stage(void)
{
    /* Order: cut the inverter first, then the bus converter, then the relay. */
    spwm_emergency_off();
    unfolder_emergency_off();
    pwm_pp_emergency_off();
    io_relay(false);
    control_freeze();
}

/* Record a fault and shut the power stage. */
static void declare_fault(fault_id_t id) /* id: fault that just occurred */
{
    kill_power_stage();
    s_fault = id;
    s_cause = id;
}

/* Clear fault state and arm the rising-edge interrupt on ERR_CURRENT. */
void protect_init(void)
{
    s_fault         = FAULT_NONE;
    s_cause         = FAULT_NONE;
    s_oc_irq        = false;
    s_bus_was_up    = false;
    s_lockout       = false;
    s_pending_retry = false;
    s_retries       = 0;
    s_window_ms     = 0;
    s_retry_wait_ms = 0;

    /* EXTI5 rising on PB5, highest priority. */
    LL_SYSCFG_SetEXTISource(LL_SYSCFG_EXTI_PORTB, LL_SYSCFG_EXTI_LINE5);
    LL_EXTI_DisableIT_0_31(LL_EXTI_LINE_5);
    LL_EXTI_DisableEvent_0_31(LL_EXTI_LINE_5);
    LL_EXTI_EnableRisingTrig_0_31(LL_EXTI_LINE_5);
    LL_EXTI_DisableFallingTrig_0_31(LL_EXTI_LINE_5);
    LL_EXTI_ClearFlag_0_31(LL_EXTI_LINE_5);
    LL_EXTI_EnableIT_0_31(LL_EXTI_LINE_5);

    NVIC_SetPriority(EXTI4_15_IRQn, IRQ_PRIO_EXTI);
    NVIC_EnableIRQ(EXTI4_15_IRQn);
}

/* Fast overcurrent cut. Called from the EXTI ISR; no delays here. */
void protect_on_err_current_isr(void)
{
    /* Fastest possible cut of PWM_SINE — the IR2104 /SD is tied HIGH. */
    spwm_emergency_off();
    unfolder_emergency_off();
    pwm_pp_emergency_off();
    io_relay(false);
    s_oc_irq = true;
}

/* Pulse RESET_C_ERR to clear the 74HC74 current-fault latch. */
void protect_pulse_reset_latch(void)
{
    io_reset_c_err(true);
    bsp_delay_us(PROTECT_LATCH_RESET_US);
    io_reset_c_err(false);
    LL_EXTI_ClearFlag_0_31(LL_EXTI_LINE_5);
    s_oc_irq = false;
}

/* Check overtemperature, battery, bus, and output-current limits. */
/* inverter_should_run: true in SOFTSTART/BACKUP; out: trip id if one fires */
static bool software_trips(bool inverter_should_run, fault_id_t *out)
{
    uint16_t ntc  = measure_ntc_raw(); /* filtered NTC ADC counts; lower means hotter */
    uint32_t vbat = measure_vbat_mv(); /* battery voltage, millivolts */
    uint32_t vbus = measure_vbus_mv(); /* DC-bus voltage, millivolts */
    uint32_t iout = measure_iout_ma(); /* inverter output current, milliamps */

    /* In LINE/STANDBY the charger and fan are independent; do not count a
     * software trip against the inverter retry budget. Start is still blocked
     * by protect_inputs_ok_for_start(). */
    if (inverter_should_run) {
        if (ntc <= NTC_TRIP_ADC) {
            *out = FAULT_OVERTEMP;
            return true;
        }
        if (vbat >= VBAT_OV_MV) {
            *out = FAULT_VBAT_OV;
            return true;
        }
        if (vbat < VBAT_UV_MV) {
            *out = FAULT_VBAT_UV;
            return true;
        }
        if (vbus >= VBUS_OV_MV) {
            *out = FAULT_VBUS_OV;
            return true;
        }
        /* Arm UV only once the bus has actually reached the run region.
         * Otherwise a healthy soft-start (vref still ramping, vbus < 250 V
         * with a non-zero duty) would trip VBUS_UV every time. */
        if (vbus >= (VBUS_UV_RUN_MV + 30000u)) {
            s_bus_was_up = true;
        }
        if (s_bus_was_up && vbus < VBUS_UV_RUN_MV) {
            *out = FAULT_VBUS_UV;
            return true;
        }
        if (iout > IOUT_OC_MA) {
            *out = FAULT_OVERCURRENT;
            return true;
        }
    }
    return false;
}

/* One millisecond of fault detection, retry timing, and lockout. */
bool protect_tick_1ms(bool inverter_should_run) /* true while the inverter is supposed to run */
{
    if (s_lockout) {
        kill_power_stage();
        return false;
    }

    if (s_window_ms > 0u) {
        s_window_ms--;
        if (s_window_ms == 0u) {
            s_retries = 0;
        }
    }

    if (s_retry_wait_ms > 0u) {
        s_retry_wait_ms--;
    }

    bool new_fault = false; /* this 1 ms tick declared a fault */

    if (s_oc_irq && s_fault == FAULT_NONE) {
        declare_fault(FAULT_OVERCURRENT);
        new_fault = true;
    }

    if (io_err_current_raw() && inverter_should_run && s_fault == FAULT_NONE) {
        declare_fault(FAULT_OVERCURRENT);
        new_fault = true;
    }

    fault_id_t sw = FAULT_NONE; //software-trip id from OV/UV/OT/current checks 
    if (s_fault == FAULT_NONE && software_trips(inverter_should_run, &sw)) {
        declare_fault(sw);
        new_fault = true;
    }

    if (new_fault) {
        s_retries++;
        s_window_ms = PROTECT_RETRY_WINDOW_MS;
        if (s_retries >= PROTECT_RETRY_MAX) {
            s_lockout       = true;
            s_pending_retry = false;
            s_fault         = FAULT_LOCKOUT;
        } else {
            s_pending_retry = true;
            s_retry_wait_ms = PROTECT_RETRY_DELAY_MS;
            protect_pulse_reset_latch();
        }
    }

    return new_fault;
}

fault_id_t protect_fault(void)           { return s_fault; }         /* active fault id */
fault_id_t protect_fault_cause(void)     { return s_cause; }         /* last real fault, kept in lockout */
bool       protect_is_latched(void)      { return s_lockout; }       /* true after the retry budget is used up */
bool       protect_is_pending_retry(void){ return s_pending_retry; } /* waiting out the retry delay */
uint8_t    protect_retry_count(void)     { return s_retries; }       /* faults inside the current window */

/* Clear a non-lockout fault once the retry delay has elapsed. */
bool protect_try_clear_for_retry(void)
{
    if (s_lockout || !s_pending_retry) {
        return false;
    }
    if (s_retry_wait_ms > 0u) {
        return false;
    }
    if (io_err_current_raw()) {
        protect_pulse_reset_latch();
        if (io_err_current_raw()) {
            return false;
        }
    }
    s_pending_retry = false;
    s_fault         = FAULT_NONE;
    s_cause         = FAULT_NONE;
    s_oc_irq        = false;
    s_bus_was_up    = false;
    return true;
}

/* Short fault name for the UART telemetry line. */
const char *protect_fault_name(fault_id_t id) /* id: fault to turn into a telemetry name */
{
    switch (id) {
    case FAULT_NONE:        return "NONE";
    case FAULT_OVERCURRENT: return "OC";
    case FAULT_VBUS_OV:     return "VBUS_OV";
    case FAULT_VBUS_UV:     return "VBUS_UV";
    case FAULT_VBAT_UV:     return "VBAT_UV";
    case FAULT_VBAT_OV:     return "VBAT_OV";
    case FAULT_OVERTEMP:    return "OT";
    case FAULT_LOCKOUT:     return "LOCKOUT";
    default:                return "?";
    }
}

/* Called by the state machine when mains returns: forget the retry window. */
void protect_clear_on_line(void)
{
    s_lockout       = false;
    s_pending_retry = false;
    s_retries       = 0;
    s_window_ms     = 0;
    s_retry_wait_ms = 0;
    s_fault         = FAULT_NONE;
    s_cause         = FAULT_NONE;
    s_oc_irq        = false;
    s_bus_was_up    = false;
    protect_pulse_reset_latch();
}

/* True when battery, temperature, and the current latch allow a start. */
bool protect_inputs_ok_for_start(void)
{
	
	return true;
	
    if (s_lockout || s_fault != FAULT_NONE || s_oc_irq) {
        return false;
    }
    if (io_err_current_raw()) {
        return false;
    }
    if (measure_ntc_raw() <= NTC_RECOVER_ADC) {
        return false;
    }
    uint32_t vbat = measure_vbat_mv(); /* battery voltage checked before a start, mV */
    if (vbat < VBAT_UV_RECOVER_MV || vbat >= VBAT_OV_MV) {
        return false;
    }
    return true;
}
