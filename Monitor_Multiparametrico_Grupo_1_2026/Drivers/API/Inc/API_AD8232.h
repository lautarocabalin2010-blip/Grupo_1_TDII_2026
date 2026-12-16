/**
 * @file API_AD8232.h
 * @brief Driver de adquisicion de ECG mediante AD8232.
 * @author Grupo 1
 * @details Adquisicion mediante ADC, DMA circular,
 *          temporizador y sincronizacion con FreeRTOS.
 */

#ifndef API_AD8232_H_
#define API_AD8232_H_

#include <stdint.h>
#include <stdbool.h>
#include "APP_Types.h"

/**
 * @brief Inicia la adquisicion de ECG.
 * @retval true Inicializacion correcta.
 * @retval false Error de inicializacion.
 */
bool AD8232_Start(void);

/**
 * @brief Actualiza las tensiones y el estado
 *        de los electrodos.
 */
void AD8232_Update(void);

/**
 * @brief Espera y procesa un bloque de muestras ECG.
 * @param[out] block Bloque de muestras filtradas.
 * @retval true Bloque procesado correctamente.
 * @retval false Error de adquisicion o procesamiento.
 */
bool AD8232_WaitBlock(ECG_Block_t *block);

/**
 * @brief Obtiene la ultima muestra filtrada.
 * @return Tension filtrada expresada en voltios.
 */
float AD8232_GetVoltage(void);

/**
 * @brief Verifica la desconexion de electrodos.
 * @retval true Electrodos desconectados.
 * @retval false Sin desconexion detectada.
 */
bool AD8232_LeadOff(void);

#endif /* API_AD8232_H_ */
