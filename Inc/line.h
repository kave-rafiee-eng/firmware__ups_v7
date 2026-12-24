#ifndef LINE_H
#define LINE_H

#include <stdbool.h>

/* Take the current raw mains reading as the starting state. */
void line_init(void);

/* 1 ms debounce of OPTO_FB. */
void line_tick_1ms(void);

/* Debounced: true if mains is considered present. */
bool line_mains_present(void);

#endif
