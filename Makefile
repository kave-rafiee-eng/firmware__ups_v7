# UPS firmware for STM32F030K6T6 — CMSIS + LL, no HAL, no RTOS
TARGET  := ups_firmware
PREFIX  := arm-none-eabi-
CC      := $(PREFIX)gcc
OBJCOPY := $(PREFIX)objcopy
SIZE    := $(PREFIX)size

SRC_DIR := Src
INC_DIR := Inc
BUILD   := build

SRCS := \
  $(SRC_DIR)/main.c \
  $(SRC_DIR)/bsp.c \
  $(SRC_DIR)/io.c \
  $(SRC_DIR)/pwm_pushpull.c \
  $(SRC_DIR)/spwm.c \
  $(SRC_DIR)/unfolder.c \
  $(SRC_DIR)/adc_dma.c \
  $(SRC_DIR)/measure.c \
  $(SRC_DIR)/control.c \
  $(SRC_DIR)/protect.c \
  $(SRC_DIR)/line.c \
  $(SRC_DIR)/state_machine.c \
  $(SRC_DIR)/uart_tx.c \
  $(SRC_DIR)/stm32f0xx_it.c \
  $(SRC_DIR)/syscalls.c \
  Drivers/CMSIS/Device/ST/STM32F0xx/Source/system_stm32f0xx.c \
  Drivers/STM32F0xx_HAL_Driver/Src/stm32f0xx_ll_adc.c \
  Drivers/STM32F0xx_HAL_Driver/Src/stm32f0xx_ll_dma.c \
  Drivers/STM32F0xx_HAL_Driver/Src/stm32f0xx_ll_exti.c \
  Drivers/STM32F0xx_HAL_Driver/Src/stm32f0xx_ll_gpio.c \
  Drivers/STM32F0xx_HAL_Driver/Src/stm32f0xx_ll_pwr.c \
  Drivers/STM32F0xx_HAL_Driver/Src/stm32f0xx_ll_rcc.c \
  Drivers/STM32F0xx_HAL_Driver/Src/stm32f0xx_ll_tim.c \
  Drivers/STM32F0xx_HAL_Driver/Src/stm32f0xx_ll_usart.c \
  Drivers/STM32F0xx_HAL_Driver/Src/stm32f0xx_ll_utils.c

ASMS := startup/startup_stm32f030x6.s

INCLUDES := \
  -I$(INC_DIR) \
  -IDrivers/CMSIS/Include \
  -IDrivers/CMSIS/Device/ST/STM32F0xx/Include \
  -IDrivers/STM32F0xx_HAL_Driver/Inc

CFLAGS := -mcpu=cortex-m0 -mthumb -std=c11 \
  -O2 -g3 -ffunction-sections -fdata-sections -fno-common \
  -Wall -Wextra -Wshadow -Wno-unused-parameter \
  -DSTM32F030x6 -DUSE_FULL_LL_DRIVER \
  $(INCLUDES)

LDFLAGS := -mcpu=cortex-m0 -mthumb \
  -T linker/STM32F030K6TX_FLASH.ld \
  -Wl,--gc-sections -Wl,-Map=$(BUILD)/$(TARGET).map \
  --specs=nano.specs --specs=nosys.specs -nostartfiles

OBJS := $(SRCS:%.c=$(BUILD)/%.o) $(ASMS:%.s=$(BUILD)/%.o)

.PHONY: all clean size

all: $(BUILD)/$(TARGET).elf $(BUILD)/$(TARGET).bin $(BUILD)/$(TARGET).hex size

$(BUILD)/%.o: %.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/%.o: %.s
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/$(TARGET).elf: $(OBJS)
	$(CC) $(CFLAGS) $(OBJS) $(LDFLAGS) -o $@

$(BUILD)/$(TARGET).bin: $(BUILD)/$(TARGET).elf
	$(OBJCOPY) -O binary $< $@

$(BUILD)/$(TARGET).hex: $(BUILD)/$(TARGET).elf
	$(OBJCOPY) -O ihex $< $@

size: $(BUILD)/$(TARGET).elf
	$(SIZE) -A -x $<
	$(SIZE) $<

clean:
	rm -rf $(BUILD)
