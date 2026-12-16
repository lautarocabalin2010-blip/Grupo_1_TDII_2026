/**
 * @file API_MAX30102.h
 * @brief Interfaz publica del modulo MAX30102.
 * @author Grupo 1
 * @details Adquisicion y procesamiento de
 *          frecuencia cardiaca y saturacion de oxigeno.
 */

#ifndef API_MAX30102_H_
#define API_MAX30102_H_

#include <stdint.h>
#include <stdbool.h>

/**
 * @brief Estados de los resultados del sensor.
 */
typedef enum
{
    MAX30102_RESULT_NONE = 0,
    MAX30102_RESULT_VALID,
    MAX30102_RESULT_PREVIOUS

} MAX30102_ResultState_t;

/**
 * @brief Inicializa y verifica el sensor MAX30102.
 * @retval true Inicializacion correcta.
 * @retval false Error de inicializacion.
 */
bool MAX30102_Start(void);

/**
 * @brief Actualiza la adquisicion y procesamiento
 *        de las muestras RED e IR.
 */
void MAX30102_Update(void);

/**
 * @brief Obtiene la frecuencia cardiaca.
 * @return Frecuencia cardiaca en BPM.
 */
int32_t MAX30102_GetBPM(void);

/**
 * @brief Obtiene la saturacion de oxigeno.
 * @return Saturacion de oxigeno en porcentaje.
 */
int32_t MAX30102_GetSpO2(void);

/**
 * @brief Verifica la presencia del dedo.
 * @retval true Dedo detectado.
 * @retval false Dedo no detectado.
 */
bool MAX30102_FingerDetected(void);

/**
 * @brief Obtiene el estado del resultado BPM.
 * @return Estado del resultado.
 */
MAX30102_ResultState_t MAX30102_GetBPMState(void);

/**
 * @brief Obtiene el estado del resultado SpO2.
 * @return Estado del resultado.
 */
MAX30102_ResultState_t MAX30102_GetSpO2State(void);

#endif /* API_MAX30102_H_ */
