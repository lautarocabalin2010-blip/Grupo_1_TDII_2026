/**
 * @file API_MAX30102.c
 * @brief Implementacion del driver MAX30102.
 * @author Grupo 1
 * @details Adquisicion de muestras RED e IR,
 *          deteccion del dedo y procesamiento
 *          de frecuencia cardiaca y SpO2.
 */

#include "i2c.h"
#include "MAX30102/MAX30102.h"
#include "MAX30102/algorithm.h"

/* Evitar conflictos con stdbool.h */
#undef true
#undef false

#include "API_MAX30102.h"

/* CONSTANTES DE CONFIGURACION */

/* Nombres propios asociados a la biblioteca original */

#define SENSOR_I2C_ADDRESS       MAX30102_ADDRESS
#define SENSOR_PART_ID_REG       REG_PART_ID
#define SENSOR_FIFO_REG          REG_FIFO_WR_PTR

#define SENSOR_RED_CURRENT       MAX30102_RED_LED_CURRENT_HIGH
#define SENSOR_IR_CURRENT        MAX30102_IR_LED_CURRENT_HIGH

#define SENSOR_BUFFER_LENGTH     MAX30102_BUFFER_LENGTH
#define SENSOR_BUFFER_SIZE       BUFFER_SIZE
#define SENSOR_SAMPLE_RATE       FS

/* Constantes propias del driver */

#define SENSOR_EXPECTED_ID       0x15U
#define SENSOR_I2C_RETRIES       3U
#define SENSOR_I2C_TIMEOUT       100U
#define SENSOR_FIFO_TIMEOUT      10U

#define SENSOR_FINGER_THRESHOLD  50000U
#define SENSOR_STABLE_SAMPLES    100U
#define SENSOR_POLL_PERIOD       2U
#define SENSOR_OUTPUT_TIMEOUT    10000U

#define SENSOR_FIFO_DEPTH        32U
#define SENSOR_FIFO_MASK         0x1FU
#define SENSOR_FIFO_REG_COUNT    3U

#define SENSOR_INVALID_VALUE     (-999)

/* Constantes de validacion y conversion */

#define SENSOR_STATUS_NOT_TESTED  255U
#define SENSOR_SPO2_MIN           0
#define SENSOR_SPO2_MAX           100
#define SENSOR_MS_PER_SECOND      1000.0f
#define SENSOR_ALGORITHM_VALID    1
#define SENSOR_ALGORITHM_INVALID  0

/* I2C1 dedicado al MAX30102. En el .ioc PB8 y PB9 no tienen etiqueta.
 * Estos alias corresponden a HAL_I2C_MspInit() de Core/Src/i2c.c. */
#define SENSOR_BUS_PORT          GPIOB
#define SENSOR_SCL_PIN           GPIO_PIN_8
#define SENSOR_SDA_PIN           GPIO_PIN_9
#define SENSOR_CLEAR_CLOCKS      9U
#define SENSOR_LINE_DELAY_MS     1U

/* El ultimo fallo se conserva incluso si el siguiente intento funciona. */
typedef enum
{
    MAX_START_OK = 0,
    MAX_START_NO_ACK = 1,
    MAX_START_ID_READ = 2,
    MAX_START_WRONG_ID = 3,
    MAX_START_CONFIG = 4,
    MAX_START_LEDS = 5,
    MAX_START_SCL_LOW = 6,
    MAX_START_SDA_LOW = 7,
    MAX_START_HAL = 8
} SensorStartError;

static volatile SensorStartError max30102_last_failure = MAX_START_OK;
static volatile SensorStartError max30102_first_failure = MAX_START_OK;
static volatile uint32_t max30102_start_attempts = 0U;
static volatile uint32_t max30102_last_hal_error = 0U;
static bool sensor_needs_recovery = false;

/* VARIABLES DE COMUNICACION */

static volatile uint8_t max30102_status =
    SENSOR_STATUS_NOT_TESTED;

static volatile uint8_t max30102_read_status =
    SENSOR_STATUS_NOT_TESTED;

static volatile uint8_t max30102_part_id = 0U;

static volatile uint8_t max30102_init_status =
    SENSOR_STATUS_NOT_TESTED;

/* VARIABLES DE ADQUISICION */

static volatile uint8_t max30102_finger = 0U;
static volatile uint16_t max30102_stable_count = 0U;

static volatile uint32_t max30102_red = 0U;
static volatile uint32_t max30102_ir = 0U;
static volatile uint32_t max30102_samples = 0U;

static uint32_t max30102_last_poll = 0U;

/* BUFFERS DE ADQUISICION */

static volatile uint32_t
    max30102_red_buffer[SENSOR_BUFFER_LENGTH];

static volatile uint32_t
    max30102_ir_buffer[SENSOR_BUFFER_LENGTH];

static volatile uint16_t max30102_buffer_index = 0U;
static volatile uint8_t max30102_buffer_ready = 0U;

/* RESULTADOS DEL ALGORITMO */

static volatile int32_t max30102_bpm =
    SENSOR_INVALID_VALUE;

static volatile int32_t max30102_spo2 =
    SENSOR_INVALID_VALUE;

static volatile int8_t max30102_bpm_valid =
    SENSOR_ALGORITHM_INVALID;

static volatile int8_t max30102_spo2_valid =
    SENSOR_ALGORITHM_INVALID;

/* VARIABLES DE DIAGNOSTICO */

static uint32_t max30102_start_tick = 0U;

static volatile uint32_t max30102_buffer_time = 0U;
static volatile float max30102_fs_real = 0.0f;

static volatile uint32_t max30102_fifo_overflows = 0U;
static volatile uint8_t max30102_fifo_pending_max = 0U;
static volatile uint32_t max30102_diag_errors = 0U;

/* VARIABLES DE VISUALIZACION */

static volatile int32_t bpm_mostrar =
    SENSOR_INVALID_VALUE;

static volatile int32_t spo2_mostrar =
    SENSOR_INVALID_VALUE;

static volatile MAX30102_ResultState_t
    bpm_mostrar_estado = MAX30102_RESULT_NONE;

static volatile MAX30102_ResultState_t
    spo2_mostrar_estado = MAX30102_RESULT_NONE;

static uint32_t bpm_last_valid = 0U;
static uint32_t spo2_last_valid = 0U;

/* FUNCIONES PRIVADAS */

/**
 * @brief Reinicia la adquisicion cuando no hay dedo.
 */
static void Sensor_ResetAcquisition(void)
{
    max30102_finger = 0U;
    max30102_stable_count = 0U;

    max30102_buffer_index = 0U;
    max30102_buffer_ready = 0U;

    max30102_bpm = SENSOR_INVALID_VALUE;
    max30102_spo2 = SENSOR_INVALID_VALUE;

    max30102_bpm_valid = SENSOR_ALGORITHM_INVALID;
    max30102_spo2_valid = SENSOR_ALGORITHM_INVALID;
}

/**
 * @brief Realiza el diagnostico del FIFO.
 */
static void Sensor_CheckFIFO(void)
{
    uint8_t fifo_regs[SENSOR_FIFO_REG_COUNT];

    if (HAL_I2C_Mem_Read(
            &hi2c1,
            SENSOR_I2C_ADDRESS,
            SENSOR_FIFO_REG,
            I2C_MEMADD_SIZE_8BIT,
            fifo_regs,
            SENSOR_FIFO_REG_COUNT,
            SENSOR_FIFO_TIMEOUT) == HAL_OK)
    {
        uint8_t pending =
            (fifo_regs[0] + SENSOR_FIFO_DEPTH
            - fifo_regs[2]) & SENSOR_FIFO_MASK;

        max30102_fifo_overflows +=
            fifo_regs[1] & SENSOR_FIFO_MASK;

        if (pending > max30102_fifo_pending_max)
        {
            max30102_fifo_pending_max = pending;
        }
    }
    else
    {
        max30102_diag_errors++;
    }
}

/**
 * @brief Almacena las muestras RED e IR.
 */
static void Sensor_StoreSample(uint32_t red,
                               uint32_t ir)
{
    max30102_red = red;
    max30102_ir = ir;

    max30102_samples++;

    /* Deteccion de presencia del dedo */

    if (red < SENSOR_FINGER_THRESHOLD ||
        ir < SENSOR_FINGER_THRESHOLD)
    {
        Sensor_ResetAcquisition();
        return;
    }

    max30102_finger = 1U;

    /* Estabilizacion de la lectura */

    if (max30102_stable_count < SENSOR_STABLE_SAMPLES)
    {
        max30102_stable_count++;
        return;
    }

    if (max30102_buffer_ready == 0U)
    {
        if (max30102_buffer_index == 0U)
        {
            max30102_start_tick = HAL_GetTick();
        }

        max30102_red_buffer[max30102_buffer_index] = red;

        max30102_ir_buffer[max30102_buffer_index] = ir;

        max30102_buffer_index++;

        if (max30102_buffer_index >= SENSOR_BUFFER_SIZE)
        {
            max30102_buffer_time =
                HAL_GetTick() - max30102_start_tick;

            if (max30102_buffer_time > 0U)
            {
            	max30102_fs_real =
            	    (SENSOR_BUFFER_SIZE - 1U)
            	    * SENSOR_MS_PER_SECOND
            	    / max30102_buffer_time;
            }

            max30102_buffer_ready = 1U;
        }
    }
}

/**
 * @brief Adquiere las muestras mediante polling.
 */
static void Sensor_Acquire(void)
{
    if (max30102_init_status != MAX30102_OK)
    {
        return;
    }

    if (HAL_GetTick() - max30102_last_poll
        < SENSOR_POLL_PERIOD)
    {
        return;
    }

    max30102_last_poll = HAL_GetTick();

    uint8_t status = 0U;

    if (Max30102_ReadInterruptStatus(&status)
        == MAX30102_OK)
    {
        if (status & (1U << INT_PPG_RDY_BIT))
        {
            uint32_t red = 0U;
            uint32_t ir = 0U;

            Sensor_CheckFIFO();

            if (Max30102_ReadFifo(&red, &ir)
                == MAX30102_OK)
            {
                Sensor_StoreSample(red, ir);
            }
        }
    }
}

/**
 * @brief Calcula la frecuencia cardiaca y SpO2.
 */
static void Sensor_Process(void)
{
    if (max30102_buffer_ready == 0U ||
        max30102_finger == 0U)
    {
        return;
    }

    int32_t bpm = SENSOR_INVALID_VALUE;
    int32_t spo2 = SENSOR_INVALID_VALUE;

    int8_t bpm_valid = SENSOR_ALGORITHM_INVALID;
    int8_t spo2_valid = SENSOR_ALGORITHM_INVALID;

    maxim_heart_rate_and_oxygen_saturation(
        max30102_ir_buffer,
        max30102_red_buffer,
        SENSOR_BUFFER_SIZE,
        0U,
        &spo2,
        &spo2_valid,
        &bpm,
        &bpm_valid);

    /* Compensacion de frecuencia de muestreo */

    if (bpm_valid == SENSOR_ALGORITHM_VALID &&
        bpm > 0 &&
        max30102_fs_real > 0.0f)
    {
        max30102_bpm = (int32_t)(
            bpm * max30102_fs_real
            / SENSOR_SAMPLE_RATE + 0.5f);

        max30102_bpm_valid = SENSOR_ALGORITHM_VALID;
    }
    else
    {
        max30102_bpm = SENSOR_INVALID_VALUE;
        max30102_bpm_valid = SENSOR_ALGORITHM_INVALID;
    }

    /* Resultado de saturacion de oxigeno */

    max30102_spo2 = spo2;
    max30102_spo2_valid = spo2_valid;

    /* Actualizar BPM mostrado */

    if (max30102_bpm_valid == SENSOR_ALGORITHM_VALID &&
        max30102_bpm > 0)
    {
        bpm_mostrar = max30102_bpm;
        bpm_last_valid = HAL_GetTick();

        bpm_mostrar_estado = MAX30102_RESULT_VALID;
    }
    else if (bpm_mostrar_estado != MAX30102_RESULT_NONE)
    {
        bpm_mostrar_estado = MAX30102_RESULT_PREVIOUS;
    }

    /* Actualizar SpO2 mostrado */

    if (max30102_spo2_valid == SENSOR_ALGORITHM_VALID &&
        max30102_spo2 >= SENSOR_SPO2_MIN &&
        max30102_spo2 <= SENSOR_SPO2_MAX)
    {
        spo2_mostrar = max30102_spo2;
        spo2_last_valid = HAL_GetTick();

        spo2_mostrar_estado = MAX30102_RESULT_VALID;
    }
    else if (spo2_mostrar_estado != MAX30102_RESULT_NONE)
    {
        spo2_mostrar_estado = MAX30102_RESULT_PREVIOUS;
    }

    /* Preparar la siguiente adquisicion */

    max30102_buffer_index = 0U;
    max30102_buffer_ready = 0U;
}

/**
 * @brief Controla la vigencia de los resultados.
 */
static void Sensor_CheckTimeout(void)
{
    if (max30102_finger == 0U ||
        HAL_GetTick() - bpm_last_valid
        >= SENSOR_OUTPUT_TIMEOUT)
    {
        bpm_mostrar = SENSOR_INVALID_VALUE;

        bpm_mostrar_estado = MAX30102_RESULT_NONE;
    }

    if (max30102_finger == 0U ||
        HAL_GetTick() - spo2_last_valid
        >= SENSOR_OUTPUT_TIMEOUT)
    {
        spo2_mostrar = SENSOR_INVALID_VALUE;

        spo2_mostrar_estado = MAX30102_RESULT_NONE;
    }
}

/* Las lineas son de drenador abierto. SET libera el pin para el pull-up. */
static void Sensor_SetLine(uint16_t pin, GPIO_PinState level)
{
    HAL_GPIO_WritePin(SENSOR_BUS_PORT, pin, level);
    HAL_Delay(SENSOR_LINE_DELAY_MS);
}

/* Un reinicio del STM32 a mitad de lectura puede dejar al MAX esperando
 * mas pulsos de reloj. Solo intervenir si SDA sigue baja y SCL esta libre. */
static SensorStartError Sensor_ClearLines(void)
{
    if (HAL_GPIO_ReadPin(SENSOR_BUS_PORT, SENSOR_SCL_PIN) == GPIO_PIN_RESET)
    {
        return MAX_START_SCL_LOW;
    }
    if (HAL_GPIO_ReadPin(SENSOR_BUS_PORT, SENSOR_SDA_PIN) == GPIO_PIN_SET)
    {
        return MAX_START_OK;
    }

    for (uint32_t i = 0U; i < SENSOR_CLEAR_CLOCKS; ++i)
    {
        Sensor_SetLine(SENSOR_SCL_PIN, GPIO_PIN_RESET);
        Sensor_SetLine(SENSOR_SCL_PIN, GPIO_PIN_SET);
        if (HAL_GPIO_ReadPin(SENSOR_BUS_PORT, SENSOR_SCL_PIN) == GPIO_PIN_RESET)
        {
            return MAX_START_SCL_LOW;
        }
        if (HAL_GPIO_ReadPin(SENSOR_BUS_PORT, SENSOR_SDA_PIN) == GPIO_PIN_SET)
        {
            /* Preparar SDA con SCL baja y finalizar con una condicion STOP. */
            Sensor_SetLine(SENSOR_SCL_PIN, GPIO_PIN_RESET);
            Sensor_SetLine(SENSOR_SDA_PIN, GPIO_PIN_RESET);
            Sensor_SetLine(SENSOR_SCL_PIN, GPIO_PIN_SET);
            Sensor_SetLine(SENSOR_SDA_PIN, GPIO_PIN_SET);
            if (HAL_GPIO_ReadPin(SENSOR_BUS_PORT, SENSOR_SCL_PIN) == GPIO_PIN_RESET)
            {
                return MAX_START_SCL_LOW;
            }
            if (HAL_GPIO_ReadPin(SENSOR_BUS_PORT, SENSOR_SDA_PIN) == GPIO_PIN_SET)
            {
                return MAX_START_OK;
            }
            break;
        }
    }
    return MAX_START_SDA_LOW;
}

/* TaskPPG es la unica usuaria de I2C1. La pantalla utiliza I2C2.
 * Restaurar la configuracion de CubeMX incluso si una linea sigue baja. */
static SensorStartError Sensor_RecoverI2C1(void)
{
    if (HAL_I2C_DeInit(&hi2c1) != HAL_OK)
    {
        return MAX_START_HAL;
    }
    /* HAL_I2C_MspDeInit deja habilitado el reloj del puerto B. */
    GPIO_InitTypeDef gpio = {0};
    gpio.Pin = SENSOR_SCL_PIN | SENSOR_SDA_PIN;
    gpio.Mode = GPIO_MODE_OUTPUT_OD;
    gpio.Pull = GPIO_NOPULL;
    gpio.Speed = GPIO_SPEED_FREQ_LOW;
    HAL_GPIO_WritePin(SENSOR_BUS_PORT, (uint16_t)gpio.Pin, GPIO_PIN_SET);
    HAL_GPIO_Init(SENSOR_BUS_PORT, &gpio);
    HAL_Delay(SENSOR_LINE_DELAY_MS);
    const SensorStartError lines = Sensor_ClearLines();

    /* HAL_I2C_Init llama a HAL_I2C_MspInit para restaurar PB8/PB9 en AF4.
       Evitar MX_I2C1_Init porque su Error_Handler detendria todo el monitor. */
    if (HAL_I2C_Init(&hi2c1) != HAL_OK ||
        HAL_I2CEx_ConfigAnalogFilter(&hi2c1, I2C_ANALOGFILTER_ENABLE) != HAL_OK ||
        HAL_I2CEx_ConfigDigitalFilter(&hi2c1, 0U) != HAL_OK)
    {
        return MAX_START_HAL;
    }
    return lines;
}

static SensorStartError Sensor_Configure(void)
{
    uint8_t part_id = 0U;
    max30102_status = HAL_I2C_IsDeviceReady(
        &hi2c1, SENSOR_I2C_ADDRESS, SENSOR_I2C_RETRIES, SENSOR_I2C_TIMEOUT);
    if (max30102_status != HAL_OK)
    {
        return MAX_START_NO_ACK;
    }

    max30102_read_status = HAL_I2C_Mem_Read(
        &hi2c1, SENSOR_I2C_ADDRESS, SENSOR_PART_ID_REG,
        I2C_MEMADD_SIZE_8BIT, &part_id, 1U, SENSOR_I2C_TIMEOUT);
    max30102_part_id = part_id;
    if (max30102_read_status != HAL_OK)
    {
        return MAX_START_ID_READ;
    }
    if (part_id != SENSOR_EXPECTED_ID)
    {
        return MAX_START_WRONG_ID;
    }

    max30102_init_status = Max30102_Init(&hi2c1);
    if (max30102_init_status != MAX30102_OK)
    {
        return MAX_START_CONFIG;
    }
    if (Max30102_Led1PulseAmplitude(SENSOR_RED_CURRENT) != MAX30102_OK ||
        Max30102_Led2PulseAmplitude(SENSOR_IR_CURRENT) != MAX30102_OK)
    {
        max30102_init_status = MAX30102_ERROR;
        return MAX_START_LEDS;
    }
    return MAX_START_OK;
}

/* FUNCIONES PUBLICAS */

/* Un intento por llamada. TaskPPG administra las pausas entre intentos. */
bool MAX30102_Start(void)
{
    max30102_start_attempts++;
    max30102_status = SENSOR_STATUS_NOT_TESTED;
    max30102_read_status = SENSOR_STATUS_NOT_TESTED;
    max30102_part_id = 0U;
    max30102_init_status = SENSOR_STATUS_NOT_TESTED;

    SensorStartError result = MAX_START_OK;
    if (sensor_needs_recovery)
    {
        result = Sensor_RecoverI2C1();
    }
    if (result == MAX_START_OK)
    {
        result = Sensor_Configure();
    }
    sensor_needs_recovery = (result != MAX_START_OK);
    if (sensor_needs_recovery)
    {
        max30102_last_hal_error = hi2c1.ErrorCode;
        max30102_last_failure = result;
        if (max30102_first_failure == MAX_START_OK)
        {
            max30102_first_failure = result;
        }
        return false;
    }
    return true;
}

void MAX30102_Update(void)
{
    Sensor_Acquire();

    Sensor_Process();

    Sensor_CheckTimeout();
}

int32_t MAX30102_GetBPM(void)
{
    return bpm_mostrar;
}

int32_t MAX30102_GetSpO2(void)
{
    return spo2_mostrar;
}

bool MAX30102_FingerDetected(void)
{
    return max30102_finger != 0U;
}

MAX30102_ResultState_t MAX30102_GetBPMState(void)
{
    return bpm_mostrar_estado;
}

MAX30102_ResultState_t MAX30102_GetSpO2State(void)
{
    return spo2_mostrar_estado;
}
