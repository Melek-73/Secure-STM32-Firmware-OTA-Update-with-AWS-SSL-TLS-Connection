################################################################################
# Automatically-generated file. Do not edit!
# Toolchain: GNU Tools for STM32 (14.3.rel1)
################################################################################

# Add inputs and outputs from these tool invocations to the build variables 
C_SRCS += \
../Src/circular_buffer.c \
../Src/esp32_client.c \
../Src/fota_crc32.c \
../Src/fota_processor.c \
../Src/fota_storage.c \
../Src/fpu.c \
../Src/main.c \
../Src/syscalls.c \
../Src/sysmem.c \
../Src/timebase.c \
../Src/uart.c 

OBJS += \
./Src/circular_buffer.o \
./Src/esp32_client.o \
./Src/fota_crc32.o \
./Src/fota_processor.o \
./Src/fota_storage.o \
./Src/fpu.o \
./Src/main.o \
./Src/syscalls.o \
./Src/sysmem.o \
./Src/timebase.o \
./Src/uart.o 

C_DEPS += \
./Src/circular_buffer.d \
./Src/esp32_client.d \
./Src/fota_crc32.d \
./Src/fota_processor.d \
./Src/fota_storage.d \
./Src/fpu.d \
./Src/main.d \
./Src/syscalls.d \
./Src/sysmem.d \
./Src/timebase.d \
./Src/uart.d 


# Each subdirectory must supply rules for building sources it contributes
Src/%.o Src/%.su Src/%.cyclo: ../Src/%.c Src/subdir.mk
	arm-none-eabi-gcc "$<" -mcpu=cortex-m4 -std=gnu11 -g3 -DDEBUG -DSTM32 -DSTM32F429ZITx -DSTM32F4 -DSTM32F429xx -c -I../Inc -I"C:/Users/foura/Downloads/FOTA-STM32F429-FOTA-complete/FOTA-firmware-final/chip_headers/CMSIS/Include" -I"C:/Users/foura/Downloads/FOTA-STM32F429-FOTA-complete/FOTA-firmware-final/chip_headers/CMSIS/Device/ST/STM32F4xx/Include" -Os -ffunction-sections -fdata-sections -Wall -fstack-usage -fcyclomatic-complexity -MMD -MP -MF"$(@:%.o=%.d)" -MT"$@" --specs=nano.specs -mfpu=fpv4-sp-d16 -mfloat-abi=hard -mthumb -o "$@"

clean: clean-Src

clean-Src:
	-$(RM) ./Src/circular_buffer.cyclo ./Src/circular_buffer.d ./Src/circular_buffer.o ./Src/circular_buffer.su ./Src/esp32_client.cyclo ./Src/esp32_client.d ./Src/esp32_client.o ./Src/esp32_client.su ./Src/fota_crc32.cyclo ./Src/fota_crc32.d ./Src/fota_crc32.o ./Src/fota_crc32.su ./Src/fota_processor.cyclo ./Src/fota_processor.d ./Src/fota_processor.o ./Src/fota_processor.su ./Src/fota_storage.cyclo ./Src/fota_storage.d ./Src/fota_storage.o ./Src/fota_storage.su ./Src/fpu.cyclo ./Src/fpu.d ./Src/fpu.o ./Src/fpu.su ./Src/main.cyclo ./Src/main.d ./Src/main.o ./Src/main.su ./Src/syscalls.cyclo ./Src/syscalls.d ./Src/syscalls.o ./Src/syscalls.su ./Src/sysmem.cyclo ./Src/sysmem.d ./Src/sysmem.o ./Src/sysmem.su ./Src/timebase.cyclo ./Src/timebase.d ./Src/timebase.o ./Src/timebase.su ./Src/uart.cyclo ./Src/uart.d ./Src/uart.o ./Src/uart.su

.PHONY: clean-Src

