#include "line.h"
#include "config.h"
#include "io.h"

static bool     s_present;   /* debounced mains-present state */
static uint16_t s_stable_ms; /* ms the raw opto has disagreed with s_present */

/* Take the current raw mains reading as the starting debounced state. */
void line_init(void)
{
    s_present   = io_mains_raw();
    s_stable_ms = 0;
}

/* Debounce OPTO_FB. The mains flag changes only after it has been stable. */
void line_tick_1ms(void)
{
    bool raw = io_mains_raw(); /* latest optocoupler reading, before debounce */
    if (raw == s_present) {
        s_stable_ms = 0;
        return;
    }
    if (s_stable_ms < 0xFFFFu) {
        s_stable_ms++;
    }
    if (s_stable_ms >= LINE_DEBOUNCE_MS) {
        s_present   = raw;
        s_stable_ms = 0;
    }
}

/* Debounced mains-present flag. */
bool line_mains_present(void)
{
    return s_present;
}
