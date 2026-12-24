#include "uart_tx.h"
#include "config.h"
#include "ll_inc.h"
#include "state_machine.h"
#include "protect.h"
#include "measure.h"
#include "pwm_pushpull.h"
#include "spwm.h"
#include "line.h"
#include "io.h"
#include "bsp.h"

#define UART_TX_BUF 256u

static uint8_t  s_buf[UART_TX_BUF];      /* TX ring buffer, bytes waiting to leave USART1 */
static volatile uint16_t s_head;         /* next free write index in s_buf */
static volatile uint16_t s_tail;         /* next byte the TX ISR will send */
static uint16_t s_telem_ms;              /* milliseconds since the last telemetry line */
static bool     s_hello_done;            /* boot banner has already been sent */

/* Send one queued byte if the transmitter is idle. */
static void kick_tx(void)
{
    /* If TXEIE is already on, the ISR owns the drain. Priming here too
     * would race and could send the same byte twice. */
    if (LL_USART_IsEnabledIT_TXE(USART1)) {
        return;
    }
    if (LL_USART_IsActiveFlag_TXE(USART1) && s_head != s_tail) {
        uint8_t c = s_buf[s_tail]; /* next byte to shift out */
        s_tail = (uint16_t)((s_tail + 1u) % UART_TX_BUF);
        LL_USART_TransmitData8(USART1, c);
        LL_USART_EnableIT_TXE(USART1);
    }
}

/* USART1 TX-empty interrupt: send the next queued byte. */
void uart_on_txe_isr(void)
{
    if (s_head == s_tail) {
        LL_USART_DisableIT_TXE(USART1);
        return;
    }
    uint8_t c = s_buf[s_tail]; /* byte taken by the TX-empty ISR */
    s_tail = (uint16_t)((s_tail + 1u) % UART_TX_BUF);
    LL_USART_TransmitData8(USART1, c);
}

/* Set up USART1 TX-only on PB6 at 115200 8N1. */
void uart_init(void)
{
    s_head = s_tail = 0;
    s_telem_ms = 0;
    s_hello_done = false;

    LL_APB1_GRP2_EnableClock(LL_APB1_GRP2_PERIPH_USART1);
    LL_RCC_SetUSARTClockSource(LL_RCC_USART1_CLKSOURCE_PCLK1);

    LL_GPIO_SetPinOutputType(PIN_UART_TX_PORT, PIN_UART_TX_PIN, LL_GPIO_OUTPUT_PUSHPULL);
    LL_GPIO_SetPinSpeed(PIN_UART_TX_PORT, PIN_UART_TX_PIN, LL_GPIO_SPEED_FREQ_HIGH);
    LL_GPIO_SetPinPull(PIN_UART_TX_PORT, PIN_UART_TX_PIN, LL_GPIO_PULL_UP);
    LL_GPIO_SetAFPin_0_7(PIN_UART_TX_PORT, PIN_UART_TX_PIN, PIN_UART_TX_AF);
    LL_GPIO_SetPinMode(PIN_UART_TX_PORT, PIN_UART_TX_PIN, LL_GPIO_MODE_ALTERNATE);

    LL_USART_Disable(USART1);
    LL_USART_SetTransferDirection(USART1, LL_USART_DIRECTION_TX);
    LL_USART_SetParity(USART1, LL_USART_PARITY_NONE);
    LL_USART_SetDataWidth(USART1, LL_USART_DATAWIDTH_8B);
    LL_USART_SetStopBitsLength(USART1, LL_USART_STOPBITS_1);
    LL_USART_SetHWFlowCtrl(USART1, LL_USART_HWCONTROL_NONE);
    LL_USART_SetOverSampling(USART1, LL_USART_OVERSAMPLING_16);
    /* 48 MHz / 115200 / 16x => BRR ≈ 417, error < 0.1 %. */
    LL_USART_SetBaudRate(USART1, SYSCLK_HZ, LL_USART_OVERSAMPLING_16, UART_BAUD);
    LL_USART_Enable(USART1);
    while (!LL_USART_IsActiveFlag_TEACK(USART1)) {
    }

    NVIC_SetPriority(USART1_IRQn, IRQ_PRIO_UART);
    NVIC_EnableIRQ(USART1_IRQn);
}

/* Copy n bytes into the TX ring. Extra bytes are dropped if the ring is full. */
void uart_write_n(const char *s, uint32_t n) /* s: bytes to queue; n: how many */
{
    for (uint32_t i = 0; i < n; i++) { /* i: index into the caller's string */
        uint16_t next = (uint16_t)((s_head + 1u) % UART_TX_BUF); /* head after this byte */
        if (next == s_tail) {
            break; /* drop on overflow */
        }
        s_buf[s_head] = (uint8_t)s[i];
        s_head = next;
    }
    kick_tx();
}

/* Queue a NUL-terminated string. */
void uart_write(const char *s) /* s: NUL-terminated text to queue */
{
    const char *p = s; /* scan pointer used to measure the string length */
    while (*p) {
        p++;
    }
    uart_write_n(s, (uint32_t)(p - s));
}

/* Queue CR+LF. */
void uart_write_crlf(void)
{
    uart_write_n("\r\n", 2);
}

/* Queue an unsigned decimal number. */
void uart_write_u32(uint32_t v) /* v: unsigned number printed in decimal */
{
    char tmp[10]; /* decimal digits, least-significant first */
    int n = 0;    /* how many digits are in tmp */
    if (v == 0u) {
        uart_write_n("0", 1);
        return;
    }
    while (v && n < 10) {
        tmp[n++] = (char)('0' + (v % 10u));
        v /= 10u;
    }
    char out[10]; /* same digits, most-significant first */
    for (int i = 0; i < n; i++) { /* i: index while reversing tmp into out */
        out[i] = tmp[n - 1 - i];
    }
    uart_write_n(out, (uint32_t)n);
}

/* Build one telemetry line: state, fault, measurements, and duty. */
static void emit_line(void)
{
    uart_write("t=");
    uart_write_u32(bsp_millis());
    uart_write(" st=");
    uart_write(sm_state_name(sm_state()));
    uart_write(" fault=");
    uart_write(protect_fault_name(protect_fault()));
    uart_write(" vbat=");
    uart_write_u32(measure_vbat_mv());
    uart_write(" vbus=");
    uart_write_u32(measure_vbus_mv());
    uart_write(" iout=");
    uart_write_u32(measure_iout_ma());
    uart_write(" ntc=");
    uart_write_u32(measure_ntc_raw());
    uart_write(" duty=");
    uart_write_u32(pwm_pp_get_duty_q15());
    uart_write(" amp=");
    uart_write_u32(spwm_get_amplitude_q15());
    uart_write(" retry=");
    uart_write_u32(protect_retry_count());
    uart_write(" mains=");
    uart_write_u32(line_mains_present() ? 1u : 0u);
    uart_write(" cf=");
    uart_write_u32(io_inverter_allowed() ? 1u : 0u);
    uart_write_crlf();
}

/* Send the boot banner once, then a telemetry line every TELEMETRY_PERIOD_MS. */
void uart_telemetry_tick_1ms(void)
{
    if (!s_hello_done) {
        uart_write("UPS FW STM32F030K6T6 48MHz 25kHz-PP 40kHz-SPWM\r\n");
        s_hello_done = true;
        s_telem_ms = 0;
        return;
    }
    if (++s_telem_ms >= TELEMETRY_PERIOD_MS) {
        s_telem_ms = 0;
        emit_line();
    }
}
