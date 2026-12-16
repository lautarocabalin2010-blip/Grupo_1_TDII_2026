/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * File Name          : freertos.c
  * Description        : Code for freertos applications
  ******************************************************************************
  * @attention
  *
  * Copyright (c) 2026 STMicroelectronics.
  * All rights reserved.
  *
  * This software is licensed under terms that can be found in the LICENSE file
  * in the root directory of this software component.
  * If no LICENSE file comes with this software, it is provided AS-IS.
  *
  ******************************************************************************
  */
/* USER CODE END Header */

/* Includes ------------------------------------------------------------------*/
#include "FreeRTOS.h"
#include "task.h"
#include "main.h"
#include "cmsis_os.h"

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */

#include "APP_Types.h"
#include "API_AD8232.h"
#include "API_MAX30102.h"
#include "API_LCD1602.h"
#include "i2c.h"
#include <stdio.h>
#include <string.h>
#include "API_UART_Bridge.h"

/* USER CODE END Includes */

/* Private typedef -----------------------------------------------------------*/
/* USER CODE BEGIN PTD */

/* USER CODE END PTD */

/* Private define ------------------------------------------------------------*/
/* USER CODE BEGIN PD */

#define PPG_TASK_PERIOD_MS     2U
#define PPG_START_FAST_TRIES   3U
#define PPG_START_FAST_MS      250U
#define PPG_START_SLOW_MS      2000U
#define ECG_ERROR_DELAY_MS     100U
#define PPG_SEND_PERIOD_MS     100U
#define COM_TASK_PERIOD_MS     10U
#define BT_SEND_PERIOD_MS      3000U
#define BT_ECG_LEASE_MS        8000U /* renovar desde PC cada 2 s */

/* Protocolo binario ECG por BLE-UART */
#define ECG_BLE_MAGIC_0         0xA5U
#define ECG_BLE_MAGIC_1         0x5AU
#define ECG_BLE_VERSION         0x01U
#define ECG_BLE_TYPE_ECG        0x01U
#define ECG_BLE_HEADER_SIZE     12U
#define ECG_BLE_CRC_SIZE        2U
#define ECG_BLE_PACKET_SIZE     (ECG_BLE_HEADER_SIZE + (2U * ECG_BLOCK_SAMPLES) + ECG_BLE_CRC_SIZE)
#define ECG_BLE_SCALE           10000.0f  /* unidades de 0,1 mV por cuenta */
#define RTOS_DIAG_PERIOD_MS    1000U

#define RTOS_ERROR_NONE        0U
#define RTOS_ERROR_STACK       1U
#define RTOS_ERROR_MALLOC      2U
#define RTOS_ERROR_QUEUE       3U
#define RTOS_ERROR_THREAD      4U

#define BT_TEXT_BUFFER_SIZE    256U
#define LCD_ADDR_7BIT          0x27U
#define LCD_ROWS               2U
#define LCD_COLS               16U
#define LCD_LINE_SIZE          (LCD_COLS + 1U)
#define LCD_VALUE_SIZE         4U
#define LCD_VALUE_MAX          999
#define BT_MV_PER_VOLT         1000L

#define LCD_REFRESH_PERIOD_MS  500U
#define LCD_RETRY_PERIOD_MS    1000U
#define LCD_BOOT_MESSAGE_MS    1200U

/* USER CODE END PD */

/* Private macro -------------------------------------------------------------*/
/* USER CODE BEGIN PM */

/* USER CODE END PM */

/* Private variables ---------------------------------------------------------*/
/* USER CODE BEGIN Variables */

static volatile bool max30102_initialized = false;
static volatile bool ad8232_initialized = false;

/* Diagnostico TaskECG */

static volatile uint32_t ecg_blocks_sent = 0;
static volatile uint32_t ecg_queue_errors = 0;
static volatile uint32_t ecg_read_errors = 0;

/* Diagnostico TaskPPG */

static volatile uint32_t ppg_data_sent = 0;
static volatile uint32_t ppg_queue_errors = 0;
static volatile uint32_t ppg_period_errors = 0;

/* Diagnostico TaskCom */

static volatile uint32_t ecg_blocks_received = 0;
static volatile uint32_t ppg_data_received = 0;
static volatile uint32_t ecg_samples_received = 0;
static volatile uint32_t ecg_ble_packets_sent = 0;
static volatile uint32_t ecg_ble_tx_errors = 0;
static volatile uint32_t bt_text_tx_errors = 0U;
static volatile uint32_t bt_format_errors = 0U;

/* Ultimos datos recibidos */

static volatile ECG_Block_t ecg_last_block = {0};
static volatile PPG_Data_t ppg_last_data = {0};

/* Variables de visualizacion */

static volatile float com_ecg_voltage = 0.0f;

static volatile int32_t com_bpm = 0;
static volatile int32_t com_spo2 = 0;

static volatile bool com_lead_off = false;
static volatile bool com_finger_detected = false;

static volatile uint8_t com_bpm_state = 0;
static volatile uint8_t com_spo2_state = 0;

/* Diagnostico general FreeRTOS */

static volatile uint32_t rtos_error =
    RTOS_ERROR_NONE;

static volatile uint32_t heap_free_bytes = 0;
static volatile uint32_t heap_min_free_bytes = 0;

static volatile uint32_t stack_ecg_free_bytes = 0;
static volatile uint32_t stack_ppg_free_bytes = 0;
static volatile uint32_t stack_com_free_bytes = 0;

static volatile uint32_t ecg_queue_pending = 0;
static volatile uint32_t ppg_queue_pending = 0;

static volatile uint32_t rtos_diag_count = 0;

static volatile uintptr_t stack_error_task = 0;
static volatile uint32_t stack_lcd_free_bytes = 0;

/* Diagnostico TaskLCD */
static volatile bool lcd_test_ok = false;
static volatile uint32_t lcd_recovery_errors = 0U;

static volatile uint32_t lcd_i2c_errors = 0;
static volatile uint32_t lcd_last_error_stage = 0;
static volatile uint32_t lcd_successful_updates = 0;

/* USER CODE END Variables */
/* Definitions for TaskECG */
osThreadId_t TaskECGHandle;
const osThreadAttr_t TaskECG_attributes = {
  .name = "TaskECG",
  .stack_size = 512 * 4,
  .priority = (osPriority_t) osPriorityHigh,
};
/* Definitions for TaskPPG */
osThreadId_t TaskPPGHandle;
const osThreadAttr_t TaskPPG_attributes = {
  .name = "TaskPPG",
  .stack_size = 2048 * 4,
  .priority = (osPriority_t) osPriorityNormal,
};
/* Definitions for TaskCom */
osThreadId_t TaskComHandle;
const osThreadAttr_t TaskCom_attributes = {
  .name = "TaskCom",
  .stack_size = 512 * 4,
  .priority = (osPriority_t) osPriorityBelowNormal,
};
/* Definitions for TaskLCD */
osThreadId_t TaskLCDHandle;
const osThreadAttr_t TaskLCD_attributes = {
  .name = "TaskLCD",
  .stack_size = 512 * 4,
  .priority = (osPriority_t) osPriorityLow,
};
/* Definitions for QueueECG */
osMessageQueueId_t QueueECGHandle;
const osMessageQueueAttr_t QueueECG_attributes = {
  .name = "QueueECG"
};
/* Definitions for QueuePPG */
osMessageQueueId_t QueuePPGHandle;
const osMessageQueueAttr_t QueuePPG_attributes = {
  .name = "QueuePPG"
};

/* Private function prototypes -----------------------------------------------*/
/* USER CODE BEGIN FunctionPrototypes */

static void RTOS_UpdateDiagnostics(void);

/* USER CODE END FunctionPrototypes */

void StartTaskECG(void *argument);
void StartTaskPPG(void *argument);
void StartTaskCom(void *argument);
void StartTaskLCD(void *argument);

void MX_FREERTOS_Init(void); /* (MISRA C 2004 rule 8.1) */

/* Hook prototypes */
void vApplicationStackOverflowHook(xTaskHandle xTask, signed char *pcTaskName);
void vApplicationMallocFailedHook(void);

/* USER CODE BEGIN 4 */

/* CRC-16/CCITT-FALSE: poly=0x1021, init=0xFFFF, refin/refout=false. */
static uint16_t ECG_BLE_CRC16(const uint8_t *data, uint16_t length)
{
    uint16_t crc = 0xFFFFU;

    for (uint16_t i = 0U; i < length; i++)
    {
        crc ^= (uint16_t)data[i] << 8;

        for (uint8_t bit = 0U; bit < 8U; bit++)
        {
            if ((crc & 0x8000U) != 0U)
            {
                crc = (uint16_t)((crc << 1) ^ 0x1021U);
            }
            else
            {
                crc = (uint16_t)(crc << 1);
            }
        }
    }

    return crc;
}

/* Construye un paquete binario con 50 muestras filtradas. */
static void ECG_BLE_BuildPacket(
    const ECG_Block_t *block,
    uint16_t sequence,
    uint8_t packet[ECG_BLE_PACKET_SIZE])
{
    packet[0] = ECG_BLE_MAGIC_0;
    packet[1] = ECG_BLE_MAGIC_1;
    packet[2] = ECG_BLE_VERSION;
    packet[3] = ECG_BLE_TYPE_ECG;

    packet[4] = (uint8_t)(sequence & 0x00FFU);
    packet[5] = (uint8_t)((sequence >> 8) & 0x00FFU);

    packet[6] = (uint8_t)(block->timestamp & 0x000000FFUL);
    packet[7] = (uint8_t)((block->timestamp >> 8) & 0x000000FFUL);
    packet[8] = (uint8_t)((block->timestamp >> 16) & 0x000000FFUL);
    packet[9] = (uint8_t)((block->timestamp >> 24) & 0x000000FFUL);

    packet[10] = block->lead_off ? 0x01U : 0x00U;
    packet[11] = (uint8_t)ECG_BLOCK_SAMPLES;

    for (uint32_t i = 0U; i < ECG_BLOCK_SAMPLES; i++)
    {
        /* La muestra llega en voltios. Se codifica en unidades de 0,1 mV. */
        float scaled = block->samples[i] * ECG_BLE_SCALE;

        if (scaled < 0.0f)
        {
            scaled = 0.0f;
        }
        else if (scaled > 65535.0f)
        {
            scaled = 65535.0f;
        }

        uint16_t sample = (uint16_t)(scaled + 0.5f);
        uint32_t offset = ECG_BLE_HEADER_SIZE + (2U * i);

        packet[offset] = (uint8_t)(sample & 0x00FFU);
        packet[offset + 1U] = (uint8_t)((sample >> 8) & 0x00FFU);
    }

    /* CRC desde VERSION hasta la última muestra; excluye MAGIC y CRC. */
    uint16_t crc = ECG_BLE_CRC16(
        &packet[2],
        (uint16_t)(ECG_BLE_PACKET_SIZE - 4U));

    packet[ECG_BLE_PACKET_SIZE - 2U] = (uint8_t)(crc & 0x00FFU);
    packet[ECG_BLE_PACKET_SIZE - 1U] = (uint8_t)((crc >> 8) & 0x00FFU);
}

void vApplicationStackOverflowHook(
    xTaskHandle xTask,
    signed char *pcTaskName)
{
    (void)pcTaskName;

    stack_error_task = (uintptr_t)xTask;

    rtos_error = RTOS_ERROR_STACK;

    Error_Handler();
}

/* Estado privado de TaskCom: solo esta tarea selecciona el formato de envio. */
typedef struct
{
    bool enabled;
    uint32_t last_command;
    uint16_t sequence;
} ComEcgState_t;

static void Com_UpdateMode(ComEcgState_t *state, uint32_t lease_ticks)
{
    const UART_Bridge_Command_t command = API_UART_Bridge_PollCommand();
    const uint32_t now = osKernelGetTickCount();
    if (command == UART_BRIDGE_CMD_TXT)
    {
        state->enabled = false;
    }
    else if (command == UART_BRIDGE_CMD_ECG)
    {
        state->enabled = true;
        state->last_command = now;
    }

    /* Si la PC desaparece, Android debe volver a recibir solo texto. */
    if (state->enabled && (now - state->last_command >= lease_ticks))
    {
        state->enabled = false;
    }
}

static void Com_ReadECG(ComEcgState_t *state)
{
    ECG_Block_t ecg_block;
    uint8_t ecg_packet[ECG_BLE_PACKET_SIZE];

    /* El limite evita que una UART lenta deje sin servicio a la otra cola. */
    const uint32_t limit = osMessageQueueGetCapacity(QueueECGHandle);
    for (uint32_t i = 0U; i < limit; i++)
    {
        if (osMessageQueueGet(QueueECGHandle, &ecg_block, NULL, 0U) != osOK)
        {
            break;
        }
        ecg_last_block = ecg_block;
        ecg_blocks_received++;
        ecg_samples_received += ECG_BLOCK_SAMPLES;
        com_ecg_voltage =
            ecg_block.samples[ECG_BLOCK_SAMPLES - 1U];
        com_lead_off = ecg_block.lead_off;
        /* Modo PC: transmite el bloque completo. Modo TXT: solo telemetria. */
        if (state->enabled)
        {
            ECG_BLE_BuildPacket(
                &ecg_block,
                state->sequence,
                ecg_packet);
            state->sequence++;
            if (API_UART_Bridge_SendBytes(
                    ecg_packet,
                    (uint16_t)sizeof(ecg_packet)) == HAL_OK)
            {
                ecg_ble_packets_sent++;
            }
            else
            {
                ecg_ble_tx_errors++;
            }
        }
    }
}

static void Com_ReadPPG(void)
{
    PPG_Data_t ppg_data;
    const uint32_t limit = osMessageQueueGetCapacity(QueuePPGHandle);
    for (uint32_t i = 0U; i < limit; i++)
    {
        if (osMessageQueueGet(QueuePPGHandle, &ppg_data, NULL, 0U) != osOK)
        {
            break;
        }
        ppg_last_data = ppg_data;
        ppg_data_received++;
        com_bpm = ppg_data.bpm;
        com_spo2 = ppg_data.spo2;
        com_bpm_state = ppg_data.bpm_state;
        com_spo2_state = ppg_data.spo2_state;
        com_finger_detected =
            ppg_data.finger_detected;
    }
}

static void Com_UpdateLed(uint32_t current_tick)
{
    /* Se mantiene el criterio del grupo: el LED solo representa el ECG. */
    const bool warning = !ad8232_initialized || (ecg_blocks_received == 0U) || com_lead_off;
    const uint32_t half_period = (osKernelGetTickFreq() + 1U) / 2U;
    const bool on = warning || (((current_tick / half_period) % 2U) == 0U);
    HAL_GPIO_WritePin(LED_ALARMA_GPIO_Port, LED_ALARMA_Pin,
                      on ? GPIO_PIN_SET : GPIO_PIN_RESET);
}

static void Com_SendText(void)
{
    char tx_buffer[BT_TEXT_BUFFER_SIZE];
    int32_t bpm_tx =
        (com_bpm_state == MAX30102_RESULT_NONE)
        ? -1 : com_bpm;
    int32_t spo2_tx =
        (com_spo2_state == MAX30102_RESULT_NONE)
        ? -1 : com_spo2;
    /* Conversion ECG a milésimas */
    int32_t ecg_milli =
        (int32_t)(com_ecg_voltage * (float)BT_MV_PER_VOLT);
    int64_t ecg_abs =
        (ecg_milli < 0)
        ? -(int64_t)ecg_milli
        : (int64_t)ecg_milli;
    /* Construccion del mensaje */
    int length = snprintf(
        tx_buffer,
        sizeof(tx_buffer),
        "Inicializacion del AD8232=%u\r\n"
        "Estado de los electrodos ECG=%u\r\n"
        "Muestra instantanea del ECG=%s%ld.%03ld\r\n"
        "BPM=%ld\r\n"
        "SpO2=%ld\r\n"
        "Deteccion del dedo=%u\r\n"
        "Estado de la medicion BPM=%u\r\n"
        "Estado de la medicion SpO2=%u\r\n"
        "\r\n",
        (unsigned int)ad8232_initialized,
        (unsigned int)com_lead_off,
        (ecg_milli < 0) ? "-" : "",
        (long)(ecg_abs / BT_MV_PER_VOLT),
        (long)(ecg_abs % BT_MV_PER_VOLT),
        (long)bpm_tx,
        (long)spo2_tx,
        (unsigned int)com_finger_detected,
        (unsigned int)com_bpm_state,
        (unsigned int)com_spo2_state
    );

    /* Nunca transmitir una trama parcial. */
    if ((length <= 0) || ((size_t)length >= sizeof(tx_buffer)))
    {
        bt_format_errors++;
        return;
    }
    if (API_UART_Bridge_Send(tx_buffer) != HAL_OK)
    {
        bt_text_tx_errors++;
    }
}

static void Display_FormatValue(char value[LCD_VALUE_SIZE], int32_t number, uint8_t state)
{
    if (state == MAX30102_RESULT_NONE || number < 0 || number > LCD_VALUE_MAX)
    {
        memcpy(value, "---", LCD_VALUE_SIZE);
        return;
    }
    /* Tres digitos y el terminador, sin truncar valores de cuatro digitos. */
    value[0] = (char)('0' + number / 100);
    value[1] = (char)('0' + (number / 10) % 10);
    value[2] = (char)('0' + number % 10);
    value[3] = '\0';
}

static void Display_FormatLines(char first[LCD_LINE_SIZE], char second[LCD_LINE_SIZE])
{
    /* Una sola instantanea para evitar mezclar dos publicaciones de TaskCom.
       No ejecutar I2C, formateo ni esperas en esta seccion critica. */
    taskENTER_CRITICAL();
    const bool ecg_ok = ad8232_initialized;
    const bool ppg_ok = max30102_initialized;
    const bool lead_off = com_lead_off;
    const bool finger = com_finger_detected;
    const int32_t bpm = com_bpm;
    const int32_t spo2 = com_spo2;
    const uint8_t bpm_state = com_bpm_state;
    const uint8_t spo2_state = com_spo2_state;
    taskEXIT_CRITICAL();

    const char *status = !ecg_ok ? "ECG: Error AD" :
                         (lead_off ? "ECG: Sin conect." : "ECG: Conectado");
    if (snprintf(first, LCD_LINE_SIZE, "%-16s", status) != (int)LCD_COLS)
    {
        memcpy(first, "ECG: -----------", LCD_LINE_SIZE);
    }

    int length;
    if (!ppg_ok)
    {
        length = snprintf(second, LCD_LINE_SIZE, "%-16s", "PPG: Error MAX");
    }
    else if (bpm_state == MAX30102_RESULT_NONE && spo2_state == MAX30102_RESULT_NONE)
    {
        length = snprintf(second, LCD_LINE_SIZE, "%-16s",
                          finger ? "PPG: Calculando" : "PPG: Sin dedo");
    }
    else
    {
        char bpm_text[LCD_VALUE_SIZE], spo2_text[LCD_VALUE_SIZE];
        Display_FormatValue(bpm_text, bpm, bpm_state);
        Display_FormatValue(spo2_text, spo2, spo2_state);
        length = snprintf(second, LCD_LINE_SIZE, "BPM:%.3s SpO2:%.3s", bpm_text, spo2_text);
    }
    if (length != (int)LCD_COLS)
    {
        memcpy(second, "PPG: -----------", LCD_LINE_SIZE);
    }
}

static bool Display_Update(char lines[LCD_ROWS][LCD_LINE_SIZE],
                           char previous[LCD_ROWS][LCD_LINE_SIZE])
{
    for (uint8_t row = 0U; row < LCD_ROWS; ++row)
    {
        for (uint8_t col = 0U; col < LCD_COLS; ++col)
        {
            if (lines[row][col] == previous[row][col])
            {
                continue;
            }
            LCD_I2C_SetCursor(row, col);
            if (LCD_I2C_GetError() != 0U)
            {
                return false;
            }
            LCD_I2C_WriteChar(lines[row][col]);
            if (LCD_I2C_GetError() != 0U)
            {
                return false;
            }
            previous[row][col] = lines[row][col];
        }
    }
    return true;
}

static bool Display_Recover(void)
{
    if (LCD_I2C_Recover())
    {
        LCD_I2C_Backlight(1);
        LCD_I2C_Clear();
        if (LCD_I2C_GetError() == 0U)
        {
            return true;
        }
    }
    lcd_recovery_errors++;
    return false;
}

/* USER CODE END 4 */

/* USER CODE BEGIN 5 */

void vApplicationMallocFailedHook(void)
{
    rtos_error = RTOS_ERROR_MALLOC;

    Error_Handler();
}

/* USER CODE END 5 */

/**
  * @brief  FreeRTOS initialization
  * @param  None
  * @retval None
  */
void MX_FREERTOS_Init(void) {
  /* USER CODE BEGIN Init */

  /* USER CODE END Init */

  /* USER CODE BEGIN RTOS_MUTEX */
  /* add mutexes, ... */
  /* USER CODE END RTOS_MUTEX */

  /* USER CODE BEGIN RTOS_SEMAPHORES */
  /* add semaphores, ... */
  /* USER CODE END RTOS_SEMAPHORES */

  /* USER CODE BEGIN RTOS_TIMERS */
  /* start timers, add new ones, ... */
  /* USER CODE END RTOS_TIMERS */

  /* Create the queue(s) */
  /* creation of QueueECG */
  QueueECGHandle = osMessageQueueNew (10, sizeof(ECG_Block_t), &QueueECG_attributes);

  /* creation of QueuePPG */
  QueuePPGHandle = osMessageQueueNew (5, sizeof(PPG_Data_t), &QueuePPG_attributes);

  /* USER CODE BEGIN RTOS_QUEUES */

  if ((QueueECGHandle == NULL) ||
      (QueuePPGHandle == NULL))
  {
      rtos_error = RTOS_ERROR_QUEUE;

      Error_Handler();
  }

  /* USER CODE END RTOS_QUEUES */

  /* Create the thread(s) */
  /* creation of TaskECG */
  TaskECGHandle = osThreadNew(StartTaskECG, NULL, &TaskECG_attributes);

  /* creation of TaskPPG */
  TaskPPGHandle = osThreadNew(StartTaskPPG, NULL, &TaskPPG_attributes);

  /* creation of TaskCom */
  TaskComHandle = osThreadNew(StartTaskCom, NULL, &TaskCom_attributes);

  /* creation of TaskLCD */
  TaskLCDHandle = osThreadNew(StartTaskLCD, NULL, &TaskLCD_attributes);

  /* USER CODE BEGIN RTOS_THREADS */

  if ((TaskECGHandle == NULL) ||
      (TaskPPGHandle == NULL) ||
      (TaskComHandle == NULL) ||
      (TaskLCDHandle == NULL))
  {
      rtos_error = RTOS_ERROR_THREAD;
      Error_Handler();
  }

  /* USER CODE END RTOS_THREADS */

  /* USER CODE BEGIN RTOS_EVENTS */
  /* add events, ... */
  /* USER CODE END RTOS_EVENTS */

}

/* USER CODE BEGIN Header_StartTaskECG */
/**
  * @brief  Function implementing the TaskECG thread.
  * @param  argument: Not used
  * @retval None
  */
/* USER CODE END Header_StartTaskECG */
void StartTaskECG(void *argument)
{
  /* USER CODE BEGIN StartTaskECG */
    (void)argument;

    ECG_Block_t ecg_block;

    const uint32_t error_delay_ticks =
        (ECG_ERROR_DELAY_MS * osKernelGetTickFreq()
         + 999U) / 1000U;

    ad8232_initialized = AD8232_Start();

    for (;;)
    {
        if (ad8232_initialized)
        {
            if (AD8232_WaitBlock(&ecg_block))
            {
                if (osMessageQueuePut(
                        QueueECGHandle,
                        &ecg_block,
                        0U,
                        0U) == osOK)
                {
                    ecg_blocks_sent++;
                }
                else
                {
                    ecg_queue_errors++;
                }
            }
            else
            {
                ecg_read_errors++;

                osDelay(error_delay_ticks);
            }
        }
        else
        {
            osDelay(error_delay_ticks);
        }
    }

  /* USER CODE END StartTaskECG */
}

/* USER CODE BEGIN Header_StartTaskPPG */
/**
* @brief Function implementing the TaskPPG thread.
* @param argument: Not used
* @retval None
*/
/* USER CODE END Header_StartTaskPPG */
void StartTaskPPG(void *argument)
{
  /* USER CODE BEGIN StartTaskPPG */
    (void)argument;

    PPG_Data_t ppg_data = {0};

    /* En Run el micro puede reiniciar con el MAX todavia alimentado.
       Si falla un intento, seguir publicando estados sin datos y reintentar. */
    const uint32_t tick_hz = osKernelGetTickFreq();
    uint32_t retry_ticks = 0U;
    uint32_t last_attempt_end = osKernelGetTickCount();
    uint32_t startup_attempts = 0U;

    const uint32_t period_ticks =
        (PPG_TASK_PERIOD_MS * osKernelGetTickFreq()
         + 999U) / 1000U;

    const uint32_t send_period_ticks =
        (PPG_SEND_PERIOD_MS * osKernelGetTickFreq()
         + 999U) / 1000U;

    uint32_t next_tick = osKernelGetTickCount();

    uint32_t last_send_tick = next_tick;

    for (;;)
    {
        if (!max30102_initialized &&
            (osKernelGetTickCount() - last_attempt_end >= retry_ticks))
        {
            if (startup_attempts < PPG_START_FAST_TRIES)
            {
                startup_attempts++;
            }
            max30102_initialized = MAX30102_Start();
            last_attempt_end = osKernelGetTickCount();
            const uint32_t retry_ms = (startup_attempts < PPG_START_FAST_TRIES)
                                      ? PPG_START_FAST_MS : PPG_START_SLOW_MS;
            retry_ticks = (retry_ms * tick_hz + 999U) / 1000U;
            /* El inicio I2C no es parte del periodo de muestreo de 2 ms. */
            next_tick = last_attempt_end;
        }
        if (max30102_initialized)
        {
            MAX30102_Update();
        }

        uint32_t current_tick =
            osKernelGetTickCount();

        /* Envio periodico de resultados */

        if ((current_tick - last_send_tick)
             >= send_period_ticks)
        {
            last_send_tick = current_tick;

            if (max30102_initialized)
            {
                ppg_data.bpm =
                    MAX30102_GetBPM();

                ppg_data.spo2 =
                    MAX30102_GetSpO2();

                ppg_data.bpm_state =
                    (uint8_t)MAX30102_GetBPMState();

                ppg_data.spo2_state =
                    (uint8_t)MAX30102_GetSpO2State();

                ppg_data.finger_detected =
                    MAX30102_FingerDetected();
            }
            else
            {
                ppg_data.bpm = 0;
                ppg_data.spo2 = 0;

                ppg_data.bpm_state =
                    MAX30102_RESULT_NONE;

                ppg_data.spo2_state =
                    MAX30102_RESULT_NONE;

                ppg_data.finger_detected = false;
            }

            ppg_data.timestamp = current_tick;

            if (osMessageQueuePut(
                    QueuePPGHandle,
                    &ppg_data,
                    0U,
                    0U) == osOK)
            {
                ppg_data_sent++;
            }
            else
            {
                ppg_queue_errors++;
            }
        }

        /* Temporizacion de la tarea */

        next_tick += period_ticks;

        if (osDelayUntil(next_tick) != osOK)
        {
            ppg_period_errors++;

            osDelay(period_ticks);

            next_tick = osKernelGetTickCount();
        }
    }

  /* USER CODE END StartTaskPPG */
}

/* USER CODE BEGIN Header_StartTaskCom */
/**
* @brief Function implementing the TaskCom thread.
* @param argument: Not used
* @retval None
*/
/* USER CODE END Header_StartTaskCom */


void StartTaskCom(void *argument)
{
    /* USER CODE BEGIN StartTaskCom */
    (void)argument;
    ComEcgState_t mode = {0};
    const uint32_t ecg_lease_ticks =
        (BT_ECG_LEASE_MS * osKernelGetTickFreq() + 999U) / 1000U;
    const uint32_t period_ticks =
        (COM_TASK_PERIOD_MS * osKernelGetTickFreq()
         + 999U) / 1000U;
    const uint32_t diag_period_ticks =
        (RTOS_DIAG_PERIOD_MS * osKernelGetTickFreq()
         + 999U) / 1000U;
    const uint32_t bt_period_ticks =
        (BT_SEND_PERIOD_MS * osKernelGetTickFreq()
         + 999U) / 1000U;
    uint32_t last_diag_tick =
        osKernelGetTickCount();
    uint32_t last_bt_send_tick =
        last_diag_tick;

    for (;;)
    {
        Com_UpdateMode(&mode, ecg_lease_ticks);
        Com_ReadECG(&mode);
        Com_ReadPPG();
        const uint32_t current_tick = osKernelGetTickCount();
        Com_UpdateLed(current_tick);
        if (current_tick - last_diag_tick >= diag_period_ticks)
        {
            last_diag_tick = current_tick;
            RTOS_UpdateDiagnostics();
        }
        if (current_tick - last_bt_send_tick >= bt_period_ticks)
        {
            last_bt_send_tick = current_tick;
            Com_SendText();
        }
        osDelay(period_ticks);
    }
    /* USER CODE END StartTaskCom */
}

/* USER CODE BEGIN Header_StartTaskLCD */
/**
* @brief Function implementing the TaskLCD thread.
* @param argument: Not used
* @retval None
*/
/* USER CODE END Header_StartTaskLCD */


void StartTaskLCD(void *argument)
{
    /* USER CODE BEGIN StartTaskLCD */
    (void)argument;
    const LCD_I2C_Config_t lcd_cfg = {
        .hi2c = &hi2c2,
        .i2c_addr = (LCD_ADDR_7BIT << 1),
        .type = LCD_I2C_16X2
    };
    char lines[LCD_ROWS][LCD_LINE_SIZE] = {0};
    char previous[LCD_ROWS][LCD_LINE_SIZE] = {0};

    LCD_I2C_Init(&lcd_cfg);
    lcd_test_ok = (LCD_I2C_GetError() == 0U);
    if (lcd_test_ok)
    {
        LCD_I2C_Backlight(1);
        LCD_I2C_Clear();
        LCD_I2C_SetCursor(0, 0);
        LCD_I2C_Print("     MONITOR");
        LCD_I2C_SetCursor(1, 0);
        LCD_I2C_Print("MULTIPARAMETRICO");
        lcd_test_ok = (LCD_I2C_GetError() == 0U);
        if (lcd_test_ok)
        {
            osDelay(LCD_BOOT_MESSAGE_MS);
        }
    }

    for (;;)
    {
        if (!lcd_test_ok)
        {
            /* Un intento por ciclo para ceder la CPU si el LCD sigue ausente. */
            lcd_test_ok = Display_Recover();
            if (!lcd_test_ok)
            {
                osDelay(LCD_RETRY_PERIOD_MS);
                continue;
            }
            /* El reinicio borra el LCD. Invalidar toda la copia anterior obliga
               a reescribir incluso los caracteres que no cambiaron. */
            memset(previous, 0, sizeof(previous));
        }
        Display_FormatLines(lines[0], lines[1]);
        if (!Display_Update(lines, previous))
        {
            lcd_i2c_errors++;
            lcd_last_error_stage = 1U;
            lcd_test_ok = false;
            osDelay(LCD_RETRY_PERIOD_MS);
            continue;
        }
        lcd_successful_updates++;
        lcd_last_error_stage = 0U;
        osDelay(LCD_REFRESH_PERIOD_MS);
    }
    /* USER CODE END StartTaskLCD */
}

/* Private application code --------------------------------------------------*/
/* USER CODE BEGIN Application */

static void RTOS_UpdateDiagnostics(void)
{
    /* Memoria heap */

    heap_free_bytes =
        xPortGetFreeHeapSize();

    heap_min_free_bytes =
        xPortGetMinimumEverFreeHeapSize();

    /* Memoria stack */

    stack_ecg_free_bytes =
        osThreadGetStackSpace(TaskECGHandle);

    stack_ppg_free_bytes =
        osThreadGetStackSpace(TaskPPGHandle);

    stack_com_free_bytes =
        osThreadGetStackSpace(TaskComHandle);
    stack_lcd_free_bytes =
        osThreadGetStackSpace(TaskLCDHandle);

    /* Ocupacion de las colas */

    ecg_queue_pending =
        osMessageQueueGetCount(QueueECGHandle);

    ppg_queue_pending =
        osMessageQueueGetCount(QueuePPGHandle);

    rtos_diag_count++;
}

/* USER CODE END Application */

