#ifndef LINE_H
#define LINE_H

#include <stdbool.h>

/* Start with mains considered absent until the first half-cycle pulse. */
void line_init(void);

/* 1 ms half-cycle OPTO_FB detect: pulse => present, timeout => lost. */
void line_tick_1ms(void);

/* True if a half-cycle mains pulse was seen within LINE_LOSS_TIMEOUT_MS. */
bool line_mains_present(void);

#endif
