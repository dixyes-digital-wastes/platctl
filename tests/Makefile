# SPDX-License-Identifier: MIT

ifeq ($(origin CC),default)
CC := gcc
endif
ARM64_CC ?= aarch64-linux-gnu-gcc
QEMU_ARM64 ?= qemu-aarch64

CFLAGS := -std=c11 -Wall -Wextra -Wconversion -Werror
BUILD_DIR := build

NATIVE_BIN := $(BUILD_DIR)/test_platctl
ARM64_BIN := $(BUILD_DIR)/test_platctl_arm64

DEPS := test_platctl.c \
	../platctl_parse.h \
	../platctl_spd.h \
	../platctl_sfp.h \
	../platctl_ec.h \
	../include/plat_rtc_ioctl.h \
	../include/plat_sfc_ioctl.h \
	../include/plat_scmi_ioctl.h \
	../include/plat_i2c_ioctl.h \
	../include/plat_spi_ioctl.h

.PHONY: all test test-arm64 clean

all: test

$(BUILD_DIR):
	mkdir -p $(BUILD_DIR)

$(NATIVE_BIN): $(DEPS) | $(BUILD_DIR)
	$(CC) $(CFLAGS) -I.. -I../include -o $@ test_platctl.c

test: $(NATIVE_BIN)
	./$(NATIVE_BIN)

$(ARM64_BIN): $(DEPS) | $(BUILD_DIR)
	$(ARM64_CC) $(CFLAGS) -I.. -I../include -static -o $@ test_platctl.c

test-arm64: $(ARM64_BIN)
	$(QEMU_ARM64) ./$(ARM64_BIN)

clean:
	rm -rf $(BUILD_DIR)
