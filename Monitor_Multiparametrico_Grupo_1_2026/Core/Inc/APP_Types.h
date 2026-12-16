/*
 * APP_Types.h
 *
 *  Created on: 12 dic 2026
 *      Author: Grupo_1
 */

#ifndef APP_TYPES_H_
#define APP_TYPES_H_

#include <stdint.h>
#include <stdbool.h>

/* Cantidad de muestras por bloque ECG */
#define ECG_BLOCK_SAMPLES 50U

/* Estructura de datos del AD8232 */
typedef struct
{
    float samples[ECG_BLOCK_SAMPLES];
    uint32_t timestamp;
    bool lead_off;

} ECG_Block_t;

/* Estructura de datos del MAX30102 */
typedef struct
{
    int32_t bpm;
    int32_t spo2;
    uint8_t bpm_state;
    uint8_t spo2_state;
    bool finger_detected;
    uint32_t timestamp;

} PPG_Data_t;

#endif /* APP_TYPES_H_ */
