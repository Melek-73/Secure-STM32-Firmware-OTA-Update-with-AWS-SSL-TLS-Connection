#ifndef CIRCULAR_BUFFER_H_
#define CIRCULAR_BUFFER_H_
#include <stdint.h>
#include "stm32f4xx.h"

/* Large enough to absorb consecutive ESP-AT +IPD indications while parsing. */
#define UART_BUFFER_SIZE 8192U

typedef enum { DEBUG_PORT = 0, SLAVE_DEV_PORT = 1 } portType;
void circular_buffer_init(void);
void buffer_send_string(const char *s, portType uart);
void buffer_clear(portType uart);
int buffer_peak(portType uart);
int buffer_read(portType uart);
void buffer_write(uint8_t c, portType uart);
int is_data(portType uart);
int is_response(portType uart, const char *str, uint32_t timeout_ms);
uint8_t buffer_overflowed(portType uart);
#endif
