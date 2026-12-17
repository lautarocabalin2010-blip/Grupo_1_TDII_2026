################################################################################
# Automatically-generated file. Do not edit!
# Toolchain: GNU Tools for STM32 (14.3.rel1)
################################################################################

# Add inputs and outputs from these tool invocations to the build variables 
C_SRCS += \
../Drivers/API/Src/API_AD8232.c \
../Drivers/API/Src/API_LCD1602.c \
../Drivers/API/Src/API_LED.c \
../Drivers/API/Src/API_MAX30102.c \
../Drivers/API/Src/API_UART_Bridge.c 

OBJS += \
./Drivers/API/Src/API_AD8232.o \
./Drivers/API/Src/API_LCD1602.o \
./Drivers/API/Src/API_LED.o \
./Drivers/API/Src/API_MAX30102.o \
./Drivers/API/Src/API_UART_Bridge.o 

C_DEPS += \
./Drivers/API/Src/API_AD8232.d \
./Drivers/API/Src/API_LCD1602.d \
./Drivers/API/Src/API_LED.d \
./Drivers/API/Src/API_MAX30102.d \
./Drivers/API/Src/API_UART_Bridge.d 


# Each subdirectory must supply rules for building sources it contributes
Drivers/API/Src/%.o Drivers/API/Src/%.su Drivers/API/Src/%.cyclo: ../Drivers/API/Src/%.c Drivers/API/Src/subdir.mk
	arm-none-eabi-gcc "$<" -mcpu=cortex-m4 -std=gnu11 -g3 -DDEBUG -DUSE_HAL_DRIVER -DSTM32F439xx -c -I../Core/Inc -I"C:/Users/lauta/Desktop/DIGITALES II/MONITOR_MULTIPARAMETRICO.zip_expanded/MONITOR_MULTIPARAMETRICO/Drivers/API/Inc" -I../Drivers/STM32F4xx_HAL_Driver/Inc -I../Drivers/STM32F4xx_HAL_Driver/Inc/Legacy -I../Drivers/CMSIS/Device/ST/STM32F4xx/Include -I../Drivers/CMSIS/Include -I../Middlewares/Third_Party/FreeRTOS/Source/include -I../Middlewares/Third_Party/FreeRTOS/Source/CMSIS_RTOS_V2 -I../Middlewares/Third_Party/FreeRTOS/Source/portable/GCC/ARM_CM4F -O0 -ffunction-sections -fdata-sections -Wall -fstack-usage -fcyclomatic-complexity -MMD -MP -MF"$(@:%.o=%.d)" -MT"$@" --specs=nano.specs -mfpu=fpv4-sp-d16 -mfloat-abi=hard -mthumb -o "$@"

clean: clean-Drivers-2f-API-2f-Src

clean-Drivers-2f-API-2f-Src:
	-$(RM) ./Drivers/API/Src/API_AD8232.cyclo ./Drivers/API/Src/API_AD8232.d ./Drivers/API/Src/API_AD8232.o ./Drivers/API/Src/API_AD8232.su ./Drivers/API/Src/API_LCD1602.cyclo ./Drivers/API/Src/API_LCD1602.d ./Drivers/API/Src/API_LCD1602.o ./Drivers/API/Src/API_LCD1602.su ./Drivers/API/Src/API_LED.cyclo ./Drivers/API/Src/API_LED.d ./Drivers/API/Src/API_LED.o ./Drivers/API/Src/API_LED.su ./Drivers/API/Src/API_MAX30102.cyclo ./Drivers/API/Src/API_MAX30102.d ./Drivers/API/Src/API_MAX30102.o ./Drivers/API/Src/API_MAX30102.su ./Drivers/API/Src/API_UART_Bridge.cyclo ./Drivers/API/Src/API_UART_Bridge.d ./Drivers/API/Src/API_UART_Bridge.o ./Drivers/API/Src/API_UART_Bridge.su

.PHONY: clean-Drivers-2f-API-2f-Src

