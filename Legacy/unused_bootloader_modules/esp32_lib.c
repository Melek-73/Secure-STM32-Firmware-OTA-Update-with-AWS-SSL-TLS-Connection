#include "esp32_lib.h"


/*	STM32 	---------------->slave device
 *	5V     	---------------->5V
 *  GND   	---------------->GND
 *  PC6(TX)   -------------->RX(16)
 * 	PC7(RX)   -------------->TX(17)
 * */

static void esp32_startup_test(void){
	/* Flush any UART-init glitch byte sitting in the ESP32 RX buffer */
	buffer_send_string("\r\n", ESP32_PORT);
	delay(200);
	/*Clear ESP uart port*/
	buffer_clear(ESP32_PORT);
	/*Send the command*/
	buffer_send_string("AT\r\n",ESP32_PORT);
	/*Wait for ok response*/
	if (is_response(ESP32_PORT, "OK\r\n", 5000U) != 1){
#ifndef ESP_DEBUG
	/**Print confirming to the debug uart*/
	//buffer_send_string("AT startup test successful\r\n",debug_port);
#endif
	}
}

static void esp32_reset(void){
	/*Clear ESP uart port*/
	buffer_clear(ESP32_PORT);
	/*Send the command*/
	buffer_send_string("AT+RST\r\n",ESP32_PORT);
	/*Wait for ok response*/
	if (is_response(ESP32_PORT, "OK\r\n", 5000U) != 1){
	/*Delay for 1 second*/
	//delay(1000);
#ifndef ESP_DEBUG
	/**Print confirming to the debug uart*/
	//buffer_send_string("AT reset successful\n\r",debug_port);
#endif
	/*Print confirmation to the debug port*/
	}
}

static void esp32_sta_mode(void){
	/*Clear ESP uart port*/
	buffer_clear(ESP32_PORT);
	/*Send the command*/
	buffer_send_string("AT+CWMODE=1\r\n",ESP32_PORT);
	/*Wait for ok response*/
	if (is_response(ESP32_PORT, "OK\r\n", 5000U) != 1){
#ifndef ESP_DEBUG
	/*Print confirmation to the debug port*/
	//buffer_send_string("STA mode set successfully\n\r",debug_port);
#endif
	}
}

static void esp32_ap_connect(char * ssid, char *password){
	char data[80];
	/*Clear ESP uart port*/
	buffer_clear(ESP32_PORT);
	//buffer_send_string("Connecting to access point\r\n",debug_port);
	/*Pass ssid , password and command into ine string packet*/
	sprintf(data,"AT+CWJAP=\"%s\",\"%s\"\r\n",ssid,password); //"wifi-name"
	/*Send the command*/
	buffer_send_string(data,ESP32_PORT);
	/*Wait for ok response*/
	if (is_response(ESP32_PORT, "OK\r\n", 5000U) != 1){
#ifndef ESP_DEBUG
	/*Print confirmation to the debug port*/
	//sprintf(data,"Connected to :\"%s\" \r\n",ssid); //"wifi-name"
	//buffer_send_string("\n\r",debug_port);
#endif
	}
}

void esp32_init(char * ssid, char *password){
	circular_buffer_init();
	esp32_reset();
#ifndef ESP_DEBUG
	//buffer_send_string("Sending AT command...\r\n", debug_port);
#endif
	esp32_startup_test();
	delay(1000);
	esp32_sta_mode();
	esp32_ap_connect(ssid,password);
}
