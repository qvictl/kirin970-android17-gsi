# SPDX-License-Identifier: Apache-2.0
CLANG ?= clang
PYTHON ?= python3

CLANG_RES_INC := $(shell $(CLANG) -print-resource-dir)/include
CFLAGS := --target=armv7a-linux-androideabi28 -marm -ffreestanding -nostdinc \
          -isystem $(CLANG_RES_INC) -fno-asynchronous-unwind-tables \
          -fno-unwind-tables -c -fPIC -O2 -Wall -Wextra -Werror

.PHONY: all clean

all: libdexfile.so

libdexfile_stub.o: libdexfile_stub.c
	$(CLANG) $(CFLAGS) $< -o $@

libdexfile.so: libdexfile_stub.o link_elf32_so.py
	$(PYTHON) link_elf32_so.py $< $@ --soname libdexfile.so

clean:
	rm -f libdexfile_stub.o libdexfile.so
