# SPDX-License-Identifier: Apache-2.0
CLANG ?= clang
AARCH64_LD ?= $(shell if [ -x /opt/gcc-linaro-6.5.0-2018.12-x86_64_aarch64-linux-gnu/bin/aarch64-linux-gnu-ld ]; then echo /opt/gcc-linaro-6.5.0-2018.12-x86_64_aarch64-linux-gnu/bin/aarch64-linux-gnu-ld; else command -v aarch64-linux-gnu-ld || command -v ld.lld; fi)
LIBC ?=
LIBLOG ?=

CLANG_RES_INC := $(shell $(CLANG) -print-resource-dir)/include
CFLAGS := --target=aarch64-linux-android35 -ffreestanding -nostdinc \
          -isystem $(CLANG_RES_INC) -Dssize_t=long \
          -c -fPIE -O2 -fno-stack-protector -fno-sanitize=shadow-call-stack \
          -Wall -Wextra -Werror

LDFLAGS := -pie --dynamic-linker /system/bin/linker64 --hash-style=gnu \
           -z now -z relro -z max-page-size=16384 --build-id -e _start \
           --no-undefined --allow-shlib-undefined

TARGET := android.hardware.radio@1.4-bridge

.PHONY: all clean check-deps

all: $(TARGET)

check-deps:
	@test -n "$(LIBC)" && test -f "$(LIBC)" || { \
		echo "ERROR: Set LIBC=/path/to/libc.so (pull from /apex/com.android.runtime/lib64/bionic/libc.so)" >&2; \
		exit 1; \
	}
	@test -n "$(LIBLOG)" && test -f "$(LIBLOG)" || { \
		echo "ERROR: Set LIBLOG=/path/to/liblog.so (pull from /system/lib64/liblog.so)" >&2; \
		exit 1; \
	}
	@test -n "$(AARCH64_LD)" || { \
		echo "ERROR: Set AARCH64_LD=/path/to/aarch64-linux-gnu-ld (or install ld.lld / binutils-aarch64-linux-gnu)" >&2; \
		exit 1; \
	}

radio_hidl14_to_11_bridge.o: radio_hidl14_to_11_bridge.c
	$(CLANG) $(CFLAGS) $< -o $@

$(TARGET): check-deps radio_hidl14_to_11_bridge.o
	$(AARCH64_LD) $(LDFLAGS) -o $@ radio_hidl14_to_11_bridge.o "$(LIBC)" "$(LIBLOG)"

clean:
	rm -f radio_hidl14_to_11_bridge.o $(TARGET)
