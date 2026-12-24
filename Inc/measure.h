#ifndef MEASURE_H
#define MEASURE_H

#include <stdint.h>

/* Zero the filtered readings until the first 1 ms sample. */
void measure_init(void);

/* Run at 1 ms: convert the latest ADC raw values and IIR-filter them. */
void measure_tick_1ms(void);

uint32_t measure_vbat_mv(void); /* filtered battery voltage, mV */
uint32_t measure_vbus_mv(void); /* filtered DC-bus voltage, mV */
uint32_t measure_iout_ma(void); /* filtered output current, mA */
uint16_t measure_ntc_raw(void);   /* filtered ADC counts, lower = hotter */

#endif
