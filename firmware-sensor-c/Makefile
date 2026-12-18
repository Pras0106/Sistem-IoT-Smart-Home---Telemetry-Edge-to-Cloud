CC      := gcc
CFLAGS  := -std=c11 -Wall -Wextra -Werror -O2 -D_POSIX_C_SOURCE=200809L -Iinclude
SIM_DEF := -DSIMULATION_MODE

BUILD_DIR := build
TARGET    := $(BUILD_DIR)/virtual_sensor
SRCS      := src/main.c src/sensor_hal.c
OBJS      := $(patsubst src/%.c,$(BUILD_DIR)/%.o,$(SRCS))

.PHONY: all debug mcu-check run clean

all: $(TARGET)

$(TARGET): $(OBJS)
	$(CC) $(CFLAGS) $(SIM_DEF) -o $@ $^

$(BUILD_DIR)/%.o: src/%.c include/telemetry_packet.h include/sensor_hal.h
	@mkdir -p $(BUILD_DIR)
	$(CC) $(CFLAGS) $(SIM_DEF) -c $< -o $@

debug: CFLAGS += -g -DDEBUG
debug: clean all

# Verify embedded MCU portability (compiles without SIMULATION_MODE)
mcu-check:
	@mkdir -p $(BUILD_DIR)/mcu
	$(CC) $(CFLAGS) -c src/sensor_hal.c -o $(BUILD_DIR)/mcu/sensor_hal.o
	$(CC) $(CFLAGS) -c src/main.c -o $(BUILD_DIR)/mcu/main.o
	@echo "MCU portability check passed."

run: all
	./$(TARGET)

clean:
	rm -rf $(BUILD_DIR)
