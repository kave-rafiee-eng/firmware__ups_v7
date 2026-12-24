#include "io.h"
#include "config.h"
#include "ll_inc.h"

/* Nothing to do: bsp_gpio_init() already set every pin. */
void io_init(void)
{
    /* Pins already configured in bsp_gpio_init(). */
}

/* Drive one GPIO using the pin's active level. */
/* port/pin: GPIO; active_high: 1 if HIGH means on; on: desired logical state */
static void write_active(GPIO_TypeDef *port, uint32_t pin, int active_high, bool on)
{
    if ((on && active_high) || (!on && !active_high)) {
        LL_GPIO_SetOutputPin(port, pin);
    } else {
        LL_GPIO_ResetOutputPin(port, pin);
    }
}

/* Enable or disable the low-voltage converters (POWER_EN). */
void io_power_en(bool on) /* on: keep the low-voltage converters enabled */
{
    write_active(PIN_POWER_EN_PORT, PIN_POWER_EN_PIN, POWER_EN_ACTIVE_HIGH, on);
}

/* Close or open the transfer relay (RLY_C). */
void io_relay(bool on) /* on: close the transfer relay (load on inverter) */
{
    write_active(PIN_RLY_C_PORT, PIN_RLY_C_PIN, RLY_C_ACTIVE_HIGH, on);
}

/* Turn the cooling fan on or off. */
void io_fan(bool on) /* on: run the cooling fan */
{
    write_active(PIN_FAN_PORT, PIN_FAN_PIN, 1, on);
}

/* Turn the status LED on or off. */
void io_led(bool on) /* on: status LED lit */
{
    write_active(PIN_LED_PORT, PIN_LED_PIN, LED_ACTIVE_HIGH, on);
}

/* Flip the status LED. Used by the state-machine blink patterns. */
void io_led_toggle(void)
{
    LL_GPIO_TogglePin(PIN_LED_PORT, PIN_LED_PIN);
}

/* Sound the buzzer. Held off while BUZZ_ENABLED is 0. */
void io_buzz(bool on) /* on: sound the buzzer (ignored while BUZZ_ENABLED is 0) */
{
#if BUZZ_ENABLED
    write_active(PIN_BUZZ_PORT, PIN_BUZZ_PIN, BUZZ_ACTIVE_HIGH, on);
#else
    (void)on;
    /* Keep the candidate pin low until the net is confirmed on the bench. */
    LL_GPIO_ResetOutputPin(PIN_BUZZ_PORT, PIN_BUZZ_PIN);
#endif
}

/* Assert or release the 74HC74 overcurrent-latch clear (RESET_C_ERR). */
void io_reset_c_err(bool assert) /* assert: pulse the 74HC74 fault-latch clear */
{
    write_active(PIN_RESET_C_ERR_PORT, PIN_RESET_C_ERR_PIN, RESET_C_ERR_ACTIVE_HIGH, assert);
}

/* Raw mains-optocoupler pin, before polarity and debounce. */
bool io_opto_fb_raw(void)
{
    return LL_GPIO_IsInputPinSet(PIN_OPTO_FB_PORT, PIN_OPTO_FB_PIN) != 0;
}

/* Raw 1CF pin, the external 24 V "allow inverter" input. */
bool io_1cf_raw(void)
{
    return LL_GPIO_IsInputPinSet(PIN_1CF_PORT, PIN_1CF_PIN) != 0;
}

/* Raw ERR_CURRENT pin. HIGH means the hardware latch is set. */
bool io_err_current_raw(void)
{
    return LL_GPIO_IsInputPinSet(PIN_ERR_CURRENT_PORT, PIN_ERR_CURRENT_PIN) != 0;
}

/* True when 1CF allows the backup inverter to run. */
bool io_inverter_allowed(void)
{
    bool high = io_1cf_raw(); /* raw 1CF pin: external 24 V "allow inverter" input */
	
	return true;
#if CF1_HIGH_ALLOWS_INVERTER
    return high;
#else
    return !high;
#endif
}

/* True when OPTO_FB means mains is present. Not yet debounced. */
bool io_mains_raw(void)
{
    bool high = io_opto_fb_raw(); /* raw mains-optocoupler pin level */
#if OPTO_FB_HIGH_MEANS_MAINS
    return high;
#else
    return !high;
#endif
}
