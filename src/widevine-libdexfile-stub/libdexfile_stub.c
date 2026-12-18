// SPDX-License-Identifier: Apache-2.0
// Copyright (C) 2026 Kirin970 Android 17 GSI Project
//
// Minimal ABI-compatible 32-bit libdexfile.so stub for legacy EMUI/HarmonyOS
// vendor Widevine DRM HAL (/vendor/preavs/lib/libunwindstack.so).
// Allows android.hardware.drm@1.1-service.widevine to link cleanly when isolated
// in /system/phh/widevine_lib/ without shadowing ART's real libdexfile.so.

#include <stdint.h>
#include <stddef.h>

#define EXPORT __attribute__((visibility("default")))

EXPORT uint32_t _ZN3art14CompactDexFile12IsMagicValidEPKh(const uint8_t *magic) {
    (void)magic;
    return 0;
}

EXPORT uint32_t _ZN3art15StandardDexFile12IsMagicValidEPKh(const uint8_t *magic) {
    (void)magic;
    return 0;
}

EXPORT void _ZN3art21ClassDataItemIterator18ReadClassDataFieldEv(void *self) {
    (void)self;
}

EXPORT void _ZN3art21ClassDataItemIterator19ReadClassDataHeaderEv(void *self) {
    (void)self;
}

EXPORT void _ZN3art21ClassDataItemIterator19ReadClassDataMethodEv(void *self) {
    (void)self;
}

EXPORT void *_ZNK3art13DexFileLoader4OpenEPKhjRKNSt3__112basic_stringIcNS3_11char_traitsIcEENS3_9allocatorIcEEEEjPKNS_10OatDexFileEbbPS9_(
    void *sret, const void *self, const void *base, uint32_t size,
    const void *location, uint32_t location_checksum,
    const void *oat_dex_file, int verify, int verify_checksum, void *error_msg) {
    (void)self;
    (void)base;
    (void)size;
    (void)location;
    (void)location_checksum;
    (void)oat_dex_file;
    (void)verify;
    (void)verify_checksum;
    (void)error_msg;
    *(void **)sret = NULL;
    return sret;
}

EXPORT void *_ZNK3art7DexFile12PrettyMethodEjb(
    void *sret, const void *self, uint32_t method_idx, int with_signature) {
    (void)self;
    (void)method_idx;
    (void)with_signature;
    uint32_t *w = (uint32_t *)sret;
    w[0] = 0;
    w[1] = 0;
    w[2] = 0;
    return sret;
}

EXPORT void * const _ZTVN3art13DexFileLoaderE[8] = {0, 0, 0, 0, 0, 0, 0, 0};
