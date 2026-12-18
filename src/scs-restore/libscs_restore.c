// SPDX-License-Identifier: Apache-2.0
// Copyright (C) 2026 Kirin970 Android 17 GSI Project
//
// Restores ARM64 ShadowCallStack pointer (x18) after fork() in zygote64/apps
// when legacy pre-Android-10 vendor blobs (e.g., Kirin 970 libGLES_mali.so)
// clobber x18 without -ffixed-x18 during Zygote preload.

#include <stdint.h>
#include <stddef.h>

extern void *mmap(void *addr, size_t length, int prot, int flags, int fd, long offset);
extern int pthread_atfork(void (*prepare)(void), void (*parent)(void), void (*child)(void));

#define SCS_SIZE 16384u
#define SCS_MASK (~((uintptr_t)(SCS_SIZE - 1u)))
#define PROT_RW 0x3
#define MAP_PRIV_ANON 0x22
#define MAP_FAIL ((void *)(uintptr_t)-1)

static uintptr_t g_saved_scs = 0;

static inline uintptr_t read_x18(void) {
    uintptr_t val;
    __asm__ volatile("mov %0, x18" : "=r"(val));
    return val;
}

static inline void write_x18(uintptr_t val) {
    __asm__ volatile("mov x18, %0" :: "r"(val) : "memory");
}

static void scs_restore_handler(void) {
    if (g_saved_scs == 0) {
        return;
    }
    uintptr_t cur = read_x18();
    if (cur < g_saved_scs || cur >= g_saved_scs + SCS_SIZE) {
        write_x18(g_saved_scs);
    }
}

__attribute__((constructor))
static void scs_restore_init(void) {
    uintptr_t cur = read_x18();
    if (cur != 0) {
        g_saved_scs = cur & SCS_MASK;
    } else {
        void *mem = mmap(NULL, SCS_SIZE, PROT_RW, MAP_PRIV_ANON, -1, 0);
        if (mem != MAP_FAIL && mem != NULL) {
            g_saved_scs = (uintptr_t)mem;
            write_x18(g_saved_scs);
        }
    }
    pthread_atfork(NULL, scs_restore_handler, scs_restore_handler);
}
