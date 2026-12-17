/**
 * @file API_LED.c
 * @brief LED activo en alto mediante BC546. Grupo 1, TDII.
 */
#include "API_LED.h"
#include "main.h"

void LED_Init(void)
{
    GPIO_InitTypeDef gpio = {0};

    /* LED_ALARMA corresponde a PE4 en main.h. */
    __HAL_RCC_GPIOE_CLK_ENABLE();
    LED_Set(false);

    gpio.Pin = LED_ALARMA_Pin;
    gpio.Mode = GPIO_MODE_OUTPUT_PP;
    gpio.Pull = GPIO_NOPULL;
    gpio.Speed = GPIO_SPEED_FREQ_LOW;
    HAL_GPIO_Init(LED_ALARMA_GPIO_Port, &gpio);
}

void LED_Set(bool on)
{
    HAL_GPIO_WritePin(LED_ALARMA_GPIO_Port, LED_ALARMA_Pin,
                      on ? GPIO_PIN_SET : GPIO_PIN_RESET);
}
