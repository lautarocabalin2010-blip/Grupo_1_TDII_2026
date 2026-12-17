#ifndef API_INC_API_UART_BRIDGE_H_
#define API_INC_API_UART_BRIDGE_H_

#include "main.h"
#include <stdint.h>

HAL_StatusTypeDef API_UART_Bridge_Send(const char *message);

HAL_StatusTypeDef API_UART_Bridge_SendBytes(
    const uint8_t *data,
    uint16_t length
);

/* Comandos recibidos por USART6 (terminados en CR o LF). */
typedef enum {
    UART_BRIDGE_CMD_NONE = 0,
    UART_BRIDGE_CMD_TXT,
    UART_BRIDGE_CMD_ECG
} UART_Bridge_Command_t;

UART_Bridge_Command_t API_UART_Bridge_PollCommand(void);
HAL_StatusTypeDef API_UART_Bridge_Init(void);

#endif
