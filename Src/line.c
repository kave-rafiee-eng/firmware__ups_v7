#include "line.h"
#include "config.h"
#include "io.h"

static bool     s_present; /* true while a recent half-cycle pulse was seen */
static uint16_t s_miss_ms; /* ms since the last mains-present sample */

/* Start with mains considered absent until the first half-cycle pulse. */
void line_init(void)
{
    s_present = false;
    s_miss_ms = LINE_LOSS_TIMEOUT_MS;
}

/* Half-cycle OPTO_FB: a 50 Hz pulse train while mains is present.
 * The idle gap of the unused half-cycle is ~10–18 ms, so mains is
 * declared lost only after LINE_LOSS_TIMEOUT_MS with no pulse.
 */
void line_tick_1ms(void)
{
    if (io_mains_raw()) {
        s_present = true;
        s_miss_ms = 0;
        return;
    }
    if (s_miss_ms < 0xFFFFu) {
        s_miss_ms++;
    }
    if (s_miss_ms >= LINE_LOSS_TIMEOUT_MS) {
        s_present = false;
    }
}

/* Debounced mains-present flag. */
bool line_mains_present(void)
{
    return s_present;
}
