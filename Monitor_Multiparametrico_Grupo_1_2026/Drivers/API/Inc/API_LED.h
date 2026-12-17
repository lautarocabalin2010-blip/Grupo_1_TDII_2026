/**
 * @file API_LED.h
 * @brief Control del LED externo del monitor. Grupo 1, TDII.
 */
#ifndef API_LED_H_
#define API_LED_H_

#include <stdbool.h>

/** Configura la salida e inicia el LED apagado. Llamar una vez al arrancar. */
void LED_Init(void);

/** Enciende el LED si on es true y lo apaga si es false. */
void LED_Set(bool on);

#endif /* API_LED_H_ */
