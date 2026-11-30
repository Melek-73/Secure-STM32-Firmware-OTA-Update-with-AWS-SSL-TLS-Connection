#ifndef ESP32_LIB_H_
#define ESP32_LIB_H_

#include <stdio.h>
#include <stdint.h>
#include "circular_buffer.h"
#include "timebase.h"

//#define esp32_port SLAVE_DEV_PORT
//#define esp32_port DEBUG_PORT
//#define debug_port DEBUG_PORT


/*
 * PC bridge architecture:
 * STM32 USART1 <-> PC bridge <-> ESP32
 */
#define ESP32_PORT              DEBUG_PORT
#define DEBUG_PORT_USED_FOR_ESP 1U

void esp32_init(char * ssid, char *password);

#endif /* ESP32_LIB_H_ */
