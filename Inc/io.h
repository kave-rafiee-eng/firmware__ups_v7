#ifndef IO_H
#define IO_H

#include <stdint.h>
#include <stdbool.h>

/* Pins are already set in bsp_gpio_init(). */
void io_init(void);

/* Enable or disable the low-voltage converters. */
void io_power_en(bool on);
/* Close or open the transfer relay. */
void io_relay(bool on);
/* Turn the cooling fan on or off. */
void io_fan(bool on);
/* Turn the status LED on or off. */
void io_led(bool on);
/* Flip the status LED. */
void io_led_toggle(void);
/* Sound the buzzer. Held off while BUZZ_ENABLED is 0. */
void io_buzz(bool on);
/* Assert or release the 74HC74 latch clear. */
void io_reset_c_err(bool assert);

/* Raw mains-optocoupler pin, before debounce. */
bool io_opto_fb_raw(void);
/* Raw 1CF pin, the external "allow inverter" input. */
bool io_1cf_raw(void);
/* Raw ERR_CURRENT pin. HIGH means the hardware latch is set. */
bool io_err_current_raw(void);

/* Convenience: true if the 1CF input currently allows inverter operation. */
bool io_inverter_allowed(void);
/* Convenience: true if OPTO_FB currently indicates mains present (raw). */
bool io_mains_raw(void);

#endif
