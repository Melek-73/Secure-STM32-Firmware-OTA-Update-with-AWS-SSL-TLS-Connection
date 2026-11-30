#include "circular_buffer.h"
#include "timebase.h"
#include <string.h>

#define CR1_RXNEIE (1U << 5)
#define CR1_TXEIE  (1U << 7)
#define SR_RXNE    (1U << 5)
#define SR_TXE     (1U << 7)

typedef struct {
    uint8_t data[UART_BUFFER_SIZE];
    volatile uint16_t head, tail;
    volatile uint8_t overflow;
} ring_t;

static ring_t rx1, tx1, rx6, tx6;
static ring_t *rx_ring(portType p) { return (p == DEBUG_PORT) ? &rx1 : (p == SLAVE_DEV_PORT ? &rx6 : 0); }
static ring_t *tx_ring(portType p) { return (p == DEBUG_PORT) ? &tx1 : (p == SLAVE_DEV_PORT ? &tx6 : 0); }
static uint16_t next_index(uint16_t i) { return (uint16_t)((i + 1U) % UART_BUFFER_SIZE); }

static void ring_put_isr(ring_t *r, uint8_t c)
{
    uint16_t n = next_index(r->head);
    if (n == r->tail) { r->overflow = 1U; return; }
    r->data[r->head] = c;
    __DMB();
    r->head = n;
}

void circular_buffer_init(void)
{
    memset(&rx1, 0, sizeof(rx1)); memset(&tx1, 0, sizeof(tx1));
    memset(&rx6, 0, sizeof(rx6)); memset(&tx6, 0, sizeof(tx6));
    USART1->CR1 |= CR1_RXNEIE;
}

void buffer_clear(portType p)
{
    ring_t *r = rx_ring(p);
    uint32_t primask;
    if (!r) return;
    primask = __get_PRIMASK(); __disable_irq();
    r->head = 0U; r->tail = 0U; r->overflow = 0U;
    if (!primask) __enable_irq();
}

int buffer_peak(portType p)
{
    ring_t *r = rx_ring(p);
    if (!r || r->head == r->tail) return -1;
    return r->data[r->tail];
}

int buffer_read(portType p)
{
    ring_t *r = rx_ring(p); int c;
    if (!r || r->head == r->tail) return -1;
    c = r->data[r->tail];
    r->tail = next_index(r->tail);
    return c;
}

int is_data(portType p)
{
    ring_t *r = rx_ring(p);
    if (!r) return -1;
    return (int)((UART_BUFFER_SIZE + r->head - r->tail) % UART_BUFFER_SIZE);
}

uint8_t buffer_overflowed(portType p)
{
    ring_t *r = rx_ring(p);
    return r ? r->overflow : 1U;
}

void buffer_write(uint8_t c, portType p)
{
    ring_t *r = tx_ring(p);
    USART_TypeDef *u = (p == DEBUG_PORT) ? USART1 : USART6;
    uint16_t n;
    if (!r) return;
    do { n = next_index(r->head); } while (n == r->tail);
    r->data[r->head] = c; __DMB(); r->head = n;
    u->CR1 |= CR1_TXEIE;
}

void buffer_send_string(const char *s, portType p)
{
    if (!s) return;
    while (*s) buffer_write((uint8_t)*s++, p);
}

int is_response(portType p, const char *token, uint32_t timeout_ms)
{
    uint32_t matched = 0U, len, start;
    if (!token || !(len = (uint32_t)strlen(token))) return -1;
    start = get_tick();
    while ((uint32_t)(get_tick() - start) < timeout_ms) {
        int ch;
        if (buffer_overflowed(p)) return -1;
        ch = buffer_read(p);
        if (ch < 0) continue;
        if ((char)ch == token[matched]) {
            if (++matched == len) return 1;
        } else {
            matched = ((char)ch == token[0]) ? 1U : 0U;
        }
    }
    return -1;
}

static void uart_irq(USART_TypeDef *u, ring_t *rx, ring_t *tx)
{
    if ((u->SR & SR_RXNE) && (u->CR1 & CR1_RXNEIE)) ring_put_isr(rx, (uint8_t)u->DR);
    if ((u->SR & SR_TXE) && (u->CR1 & CR1_TXEIE)) {
        if (tx->head == tx->tail) u->CR1 &= ~CR1_TXEIE;
        else { uint8_t c = tx->data[tx->tail]; tx->tail = next_index(tx->tail); u->DR = c; }
    }
}

void USART1_IRQHandler(void) { uart_irq(USART1, &rx1, &tx1); }
void USART6_IRQHandler(void) { uart_irq(USART6, &rx6, &tx6); }
