#include "API_UART_Bridge.h"
#include "usart.h"
#include "cmsis_os.h"
#include <string.h>

#define UART_TX_BUFFER_SIZE 256U
#define UART_TX_TIMEOUT_MS  200U
#define BT_STARTUP_DELAY_MS 1000U

static uint8_t tx_buffer[UART_TX_BUFFER_SIZE];
static volatile uint8_t tx_busy = 0U;


/**
 * @brief Espera el arranque del modulo Bluetooth
 *        y transmite el mensaje inicial.
 * @return Estado de la transmision UART.
 */
HAL_StatusTypeDef API_UART_Bridge_Init(void)
{
    HAL_Delay(BT_STARTUP_DELAY_MS);

    return API_UART_Bridge_Send("BLUETOOTH CONECTADO\r\n");
}

/* RX por interrupcion: comandos cortos, sin bloquear TaskCom. */
static uint8_t rx_byte;
static uint8_t rx_line[3];
static uint8_t rx_len = 0U;
static uint8_t rx_discard = 0U;
static volatile UART_Bridge_Command_t rx_command = UART_BRIDGE_CMD_NONE;

static void UART_Bridge_ParseByte(uint8_t byte)
{
    if ((byte == '\r') || (byte == '\n'))
    {
        if ((!rx_discard) && (rx_len == 3U))
        {
            if (memcmp(rx_line, "ECG", 3U) == 0)
                rx_command = UART_BRIDGE_CMD_ECG;
            else if (memcmp(rx_line, "TXT", 3U) == 0)
                rx_command = UART_BRIDGE_CMD_TXT;
        }
        rx_len = 0U;
        rx_discard = 0U;
    }
    else if (!rx_discard)
    {
        if (rx_len < sizeof(rx_line))
            rx_line[rx_len++] = byte;
        else
            rx_discard = 1U;
    }
}

/* Se invoca desde TaskCom; inicia RX y recupera la recepcion si se detuvo. */
UART_Bridge_Command_t API_UART_Bridge_PollCommand(void)
{
    UART_Bridge_Command_t command;
    uint32_t primask = __get_PRIMASK();
    __disable_irq();
    if (huart6.RxState == HAL_UART_STATE_READY)
        (void)HAL_UART_Receive_IT(&huart6, &rx_byte, 1U);
    command = rx_command;
    rx_command = UART_BRIDGE_CMD_NONE;
    __set_PRIMASK(primask);
    return command;
}

void HAL_UART_RxCpltCallback(UART_HandleTypeDef *huart)
{
    if (huart != &huart6)
        return;
    /* En caso de error, HAL_UART_ErrorCallback gestiona el rearme. */
    if (huart->ErrorCode != HAL_UART_ERROR_NONE)
        return;
    UART_Bridge_ParseByte(rx_byte);
    (void)HAL_UART_Receive_IT(huart, &rx_byte, 1U);
}

void HAL_UART_ErrorCallback(UART_HandleTypeDef *huart)
{
    if (huart != &huart6)
        return;
    rx_len = 0U;
    rx_discard = 1U;  /* descartar hasta el siguiente delimitador */
    if (huart->RxState == HAL_UART_STATE_READY)
        (void)HAL_UART_Receive_IT(huart, &rx_byte, 1U);
}

/* Transmision de mensajes de texto */
HAL_StatusTypeDef API_UART_Bridge_Send(const char *message)
{
    if (message == NULL)
    {
        return HAL_ERROR;
    }

    return HAL_UART_Transmit(
        &huart6,
        (uint8_t *)message,
        strlen(message),
        100U
    );
}

/* Transmision binaria mediante interrupciones */
HAL_StatusTypeDef API_UART_Bridge_SendBytes(
    const uint8_t *data,
    uint16_t length)
{
    if ((data == NULL) ||
        (length == 0U) ||
        (length > UART_TX_BUFFER_SIZE))
    {
        return HAL_ERROR;
    }

    if (osKernelGetState() != osKernelRunning)
    {
        return HAL_ERROR;
    }

    if (tx_busy)
    {
        return HAL_BUSY;
    }

    memcpy(tx_buffer, data, length);

    tx_busy = 1U;

    HAL_StatusTypeDef status =
        HAL_UART_Transmit_IT(&huart6, tx_buffer, length);

    if (status != HAL_OK)
    {
        tx_busy = 0U;
        return status;
    }

    uint32_t timeout_ticks =
        (UART_TX_TIMEOUT_MS * osKernelGetTickFreq()
         + 999U) / 1000U;

    uint32_t start_tick = osKernelGetTickCount();

    /* HAL_UART_GetState combina TX y RX. RX queda activo permanentemente;
     * esperar solo el estado de transmision evita falsos timeouts. */
    while (huart6.gState != HAL_UART_STATE_READY)
    {
        if ((osKernelGetTickCount() - start_tick)
             >= timeout_ticks)
        {
            (void)HAL_UART_AbortTransmit(&huart6);
            tx_busy = 0U;
            return HAL_TIMEOUT;
        }

        osDelay(1U);
    }

    tx_busy = 0U;

    return HAL_OK;
}
