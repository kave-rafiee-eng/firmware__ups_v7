#include "measure.h"
#include "adc_dma.h"
#include "config.h"

static uint32_t s_vbat_mv; /* filtered battery voltage, millivolts */
static uint32_t s_vbus_mv; /* filtered DC-bus voltage, millivolts */
static uint32_t s_iout_ma; /* filtered inverter output current, milliamps */
static uint16_t s_ntc;     /* filtered NTC ADC counts; lower means hotter */
static uint8_t  s_seeded;  /* 0 until the filter has taken its first sample */

/* One step of the measurement low-pass filter. */
static uint32_t iir(uint32_t y, uint32_t x) /* y: previous filtered value; x: new sample */
{
    /* y += (x - y) / 2^K , unsigned-safe when x and y are in the same range. */
    if (x >= y) {
        return y + ((x - y) >> MEAS_IIR_SHIFT);
    }
    return y - ((y - x) >> MEAS_IIR_SHIFT);
}

/* Zero the filtered readings. NTC starts at full scale (cold) until the first sample. */
void measure_init(void)
{
    s_vbat_mv = 0;
    s_vbus_mv = 0;
    s_iout_ma = 0;
    s_ntc     = 4095;
    s_seeded  = 0;
}

/* Scale the latest ADC samples into mV and mA, then filter them. */
void measure_tick_1ms(void)
{
    uint16_t raw_i    = adc_raw(ADC_IDX_IOUT); /* raw ADC of the output-current shunt (C_FB) */
    uint16_t raw_ntc  = adc_raw(ADC_IDX_NTC);  /* raw ADC of the NTC divider */
    uint16_t raw_vbus = adc_raw(ADC_IDX_VBUS); /* raw ADC of the DC-bus divider */
    uint16_t raw_vbat = adc_raw(ADC_IDX_VBAT); /* raw ADC of the battery divider */

    uint32_t vbat = ((uint32_t)raw_vbat * VBAT_NUM) / VBAT_DEN; /* instantaneous battery voltage, mV */
    uint32_t vbus = (uint32_t)(((uint64_t)raw_vbus * (uint64_t)VBUS_NUM) / (uint64_t)VBUS_DEN); /* instantaneous bus voltage, mV */
    uint32_t iout = ((uint32_t)raw_i * IOUT_NUM) / IOUT_DEN; /* instantaneous output current, mA */

    if (!s_seeded) {
        s_vbat_mv = vbat;
        s_vbus_mv = vbus;
        s_iout_ma = iout;
        s_ntc     = raw_ntc;
        s_seeded  = 1;
        return;
    }
    s_vbat_mv = iir(s_vbat_mv, vbat);
    s_vbus_mv = iir(s_vbus_mv, vbus);
    s_iout_ma = iir(s_iout_ma, iout);
    s_ntc     = (uint16_t)iir(s_ntc, raw_ntc);
}

uint32_t measure_vbat_mv(void) { return s_vbat_mv; } /* filtered battery voltage, mV */
uint32_t measure_vbus_mv(void) { return s_vbus_mv; } /* filtered DC-bus voltage, mV */
uint32_t measure_iout_ma(void) { return s_iout_ma; } /* filtered output current, mA */
uint16_t measure_ntc_raw(void) { return s_ntc; }     /* filtered NTC ADC; lower means hotter */
