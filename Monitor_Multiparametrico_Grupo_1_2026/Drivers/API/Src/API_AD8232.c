/**
 * @file API_AD8232.c
 * @brief Implementacion del driver AD8232.
 * @author Grupo 1
 * @details Adquisicion mediante ADC, DMA circular,
 *          TIM2 a 500 Hz y FreeRTOS.
 */

#include "API_AD8232.h"
#include "adc.h"
#include "tim.h"
#include "gpio.h"
#include "cmsis_os.h"

/* CONSTANTES DE CONFIGURACION */

#define ECG_HALF_BUFFER_SIZE ECG_BLOCK_SAMPLES
#define ECG_BUFFER_SIZE      (2U * ECG_HALF_BUFFER_SIZE)

#define ECG_ADC_VREF         3.3f
#define ECG_ADC_MAX_VALUE    4095.0f

#define ECG_RAW_QUEUE_LENGTH 4U
#define ECG_WAIT_TIMEOUT_MS  300U

/* Nombres propios del driver asociados
 * a las definiciones generadas por CubeMX.
 */

#define ECG_LO_PLUS_PORT     LO_PLUS_GPIO_Port
#define ECG_LO_PLUS_PIN      LO_PLUS_Pin
#define ECG_LO_MINUS_PORT    LO_MINUS_GPIO_Port
#define ECG_LO_MINUS_PIN     LO_MINUS_Pin

/* ESTRUCTURA PRIVADA DE ADQUISICION */

typedef struct
{
    uint16_t samples[ECG_HALF_BUFFER_SIZE];
    uint32_t timestamp;
    uint32_t sequence;

} ECG_RawBlock_t;

/* OBJETOS DE SINCRONIZACION */

static osMessageQueueId_t raw_queue = NULL;

/* VARIABLES DE ADQUISICION */

static volatile uint16_t ecg_buffer[ECG_BUFFER_SIZE];

static volatile uint32_t adc_value = 0;
static volatile float voltage = 0.0f;

static volatile uint8_t lo_plus = 0;
static volatile uint8_t lo_minus = 0;
static volatile uint8_t falla_ecg = 0;
static volatile uint8_t adc_ok = 0;

/* VARIABLES DE DIAGNOSTICO */

static volatile uint32_t half_count = 0;
static volatile uint32_t full_count = 0;
static volatile uint32_t sample_count = 0;

static volatile uint32_t lost_blocks = 0;
static volatile uint32_t processed_blocks = 0;
static volatile uint32_t adc_error_count = 0;
static volatile uint32_t timeout_count = 0;

static uint32_t block_sequence = 0;
static uint32_t expected_sequence = 0;

/* VARIABLES DEL FILTRO */

static volatile float ecg_filtered[ECG_BUFFER_SIZE];

static volatile float filtered_value = 0.0f;
static volatile float filtered_voltage = 0.0f;
static volatile uint32_t filtered_count = 0;

/*
 * Filtro Notch IIR de segundo orden.
 * Frecuencia de muestreo: 500 Hz.
 * Frecuencia de rechazo: 50 Hz.
 * Factor de calidad Q: aproximadamente 10.
 */

static const float b0 =  0.9695312529f;
static const float b1 = -1.5687345204f;
static const float b2 =  0.9695312529f;
static const float a1 = -1.5687345204f;
static const float a2 =  0.9390625058f;

/* ESTADOS ANTERIORES DEL FILTRO */

static float x1 = 0.0f;
static float x2 = 0.0f;
static float y1 = 0.0f;
static float y2 = 0.0f;

/* FUNCIONES PRIVADAS */

/**
 * @brief Aplica el filtro Notch de 50 Hz.
 */

static float Notch_Filter(float x0)
{
    float y0;

    y0 = b0 * x0
       + b1 * x1
       + b2 * x2
       - a1 * y1
       - a2 * y2;

    x2 = x1;
    x1 = x0;

    y2 = y1;
    y1 = y0;

    return y0;
}

/**
 * @brief Reinicia los estados del filtro.
 */

static void Notch_Reset(float sample)
{
    x1 = sample;
    x2 = sample;

    y1 = sample;
    y2 = sample;
}

/**
 * @brief Copia un bloque DMA a la cola privada.
 * @warning Se ejecuta en contexto de interrupcion.
 */

static void ECG_PublishRawBlock(uint32_t offset)
{
    ECG_RawBlock_t raw_block;

    raw_block.timestamp = osKernelGetTickCount();
    raw_block.sequence = block_sequence++;

    sample_count += ECG_HALF_BUFFER_SIZE;

    for (uint32_t i = 0;
         i < ECG_HALF_BUFFER_SIZE;
         i++)
    {
        raw_block.samples[i] =
            ecg_buffer[offset + i];
    }

    if (raw_queue == NULL)
    {
        lost_blocks++;
        return;
    }

    if (osMessageQueuePut(raw_queue,
                          &raw_block,
                          0U,
                          0U) != osOK)
    {
        lost_blocks++;
    }
}

/* FUNCIONES PUBLICAS */

/**
 * @brief Inicializa la adquisicion de ECG.
 * @note Debe ejecutarse desde TaskECG.
 */

bool AD8232_Start(void)
{
    raw_queue = osMessageQueueNew(
        ECG_RAW_QUEUE_LENGTH,
        sizeof(ECG_RawBlock_t),
        NULL);

    if (raw_queue == NULL)
    {
        return false;
    }

    if (HAL_ADC_Start_DMA(
            &hadc1,
            (uint32_t *)ecg_buffer,
            ECG_BUFFER_SIZE) != HAL_OK)
    {
        osMessageQueueDelete(raw_queue);
        raw_queue = NULL;

        return false;
    }

    if (HAL_TIM_Base_Start(&htim2) != HAL_OK)
    {
        HAL_ADC_Stop_DMA(&hadc1);

        osMessageQueueDelete(raw_queue);
        raw_queue = NULL;

        return false;
    }

    return true;
}

/**
 * @brief Actualiza tensiones y electrodos.
 */

void AD8232_Update(void)
{
    voltage = adc_value * ECG_ADC_VREF
              / ECG_ADC_MAX_VALUE;

    filtered_voltage = filtered_value
                       * ECG_ADC_VREF
                       / ECG_ADC_MAX_VALUE;

    lo_plus = HAL_GPIO_ReadPin(
        ECG_LO_PLUS_PORT,
        ECG_LO_PLUS_PIN);

    lo_minus = HAL_GPIO_ReadPin(
        ECG_LO_MINUS_PORT,
        ECG_LO_MINUS_PIN);

    falla_ecg = lo_plus || lo_minus;
}

/**
 * @brief Espera y procesa un bloque de ECG.
 * @note Se ejecuta en contexto de tarea.
 */

bool AD8232_WaitBlock(ECG_Block_t *block)
{
    ECG_RawBlock_t raw_block;

    if ((block == NULL) || (raw_queue == NULL))
    {
        return false;
    }

    const uint32_t timeout_ticks =
        (ECG_WAIT_TIMEOUT_MS
         * osKernelGetTickFreq()
         + 999U) / 1000U;

    if (osMessageQueueGet(raw_queue,
                          &raw_block,
                          NULL,
                          timeout_ticks) != osOK)
    {
        timeout_count++;
        adc_ok = 0U;

        return false;
    }

    /* Reinicio del filtro ante discontinuidades */

    if ((processed_blocks == 0U) ||
        (raw_block.sequence != expected_sequence))
    {
        Notch_Reset((float)raw_block.samples[0]);
    }

    expected_sequence = raw_block.sequence + 1U;

    /* Procesamiento de las muestras */

    uint32_t offset =
        (raw_block.sequence % 2U)
        * ECG_HALF_BUFFER_SIZE;

    for (uint32_t i = 0;
         i < ECG_HALF_BUFFER_SIZE;
         i++)
    {
        float filtered_sample =
            Notch_Filter(
                (float)raw_block.samples[i]);

        ecg_filtered[offset + i] =
            filtered_sample;

        block->samples[i] =
            filtered_sample * ECG_ADC_VREF
            / ECG_ADC_MAX_VALUE;
    }

    adc_value =
        raw_block.samples[ECG_HALF_BUFFER_SIZE - 1U];

    filtered_value =
        ecg_filtered[offset
                     + ECG_HALF_BUFFER_SIZE - 1U];

    filtered_count += ECG_HALF_BUFFER_SIZE;
    processed_blocks++;

    AD8232_Update();

    block->timestamp = raw_block.timestamp;
    block->lead_off = AD8232_LeadOff();

    adc_ok = 1U;

    return true;
}

/**
 * @brief Obtiene la ultima tension filtrada.
 */

float AD8232_GetVoltage(void)
{
    return filtered_voltage;
}

/**
 * @brief Verifica la desconexion de electrodos.
 */

bool AD8232_LeadOff(void)
{
    return falla_ecg != 0U;
}

/* CALLBACKS DEL ADC */

/**
 * @brief Primera mitad del buffer DMA disponible.
 */

void HAL_ADC_ConvHalfCpltCallback(
    ADC_HandleTypeDef *hadc)
{
    if (hadc->Instance == ADC1)
    {
        half_count++;

        ECG_PublishRawBlock(0U);
    }
}

/**
 * @brief Segunda mitad del buffer DMA disponible.
 */

void HAL_ADC_ConvCpltCallback(
    ADC_HandleTypeDef *hadc)
{
    if (hadc->Instance == ADC1)
    {
        full_count++;

        ECG_PublishRawBlock(
            ECG_HALF_BUFFER_SIZE);
    }
}

/**
 * @brief Detecta errores durante la adquisicion.
 */

void HAL_ADC_ErrorCallback(
    ADC_HandleTypeDef *hadc)
{
    if (hadc->Instance == ADC1)
    {
        adc_ok = 0U;
        adc_error_count++;
    }
}
