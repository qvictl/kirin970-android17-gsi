/*
 * Copyright (C) 2026 Kirin 970 Android 17 GSI Project
 * SPDX-License-Identifier: Apache-2.0
 *
 * Out-of-process /dev/hwbinder bridge translating Android 17 framework
 * android.hardware.audio@5.0 and android.hardware.audio.effect@5.0 calls
 * to stock vendor android.hardware.audio@4.0 and effect@4.0 HAL services.
 *
 * Using an out-of-process daemon avoids Clang CFI vcall checks inside
 * Android 17 libaudiohal@5.0.so and isolates all HIDL 5.0<->4.0 wire
 * differences cleanly in a standalone system HAL service.
 */

#include <stdatomic.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* ---- Minimal Bionic / POSIX / liblog ABI declarations ---- */

#define O_RDWR 00000002
#define O_CLOEXEC 02000000
#define PROT_READ 0x1
#define MAP_PRIVATE 0x02
#define MAP_FAILED ((void *)-1)
#define EINTR 4

#define ANDROID_LOG_DEBUG 3
#define ANDROID_LOG_INFO 4
#define ANDROID_LOG_WARN 5
#define ANDROID_LOG_ERROR 6

typedef struct {
    int32_t __private[10];
} bionic_mutex_t;

typedef unsigned long bionic_pthread_t;

extern int open(const char *pathname, int flags, ...);
extern int close(int fd);
extern int ioctl(int fd, int request, ...);
extern void *mmap(void *addr, size_t len, int prot, int flags, int fd, long offset);
extern int munmap(void *addr, size_t len);
extern void *malloc(size_t size);
extern void *calloc(size_t nmemb, size_t size);
extern void *realloc(void *ptr, size_t size);
extern void free(void *ptr);
extern void *memcpy(void *dest, const void *src, size_t n);
extern void *memset(void *s, int c, size_t n);
extern int memcmp(const void *s1, const void *s2, size_t n);
extern size_t strlen(const char *s);
extern int strncmp(const char *s1, const char *s2, size_t n);
extern char *strstr(const char *haystack, const char *needle);
extern int usleep(unsigned int usec);
extern int pthread_create(bionic_pthread_t *thread, const void *attr,
                          void *(*start_routine)(void *), void *arg);
extern int pthread_detach(bionic_pthread_t thread);
extern int pthread_mutex_init(bionic_mutex_t *mutex, const void *attr);
extern int pthread_mutex_lock(bionic_mutex_t *mutex);
extern int pthread_mutex_unlock(bionic_mutex_t *mutex);
extern int *__errno(void);
extern void exit(int status) __attribute__((noreturn));
extern int __android_log_print(int prio, const char *tag, const char *fmt, ...);

#define errno (*__errno())

struct bionic_structors {
    void (*preinit_array)(void);
    void (*init_array)(void);
    void (*fini_array)(void);
    void *reserved;
};

extern void __libc_init(void *raw_args, void (*onexit)(void),
                        int (*slingshot)(int, char **, char **),
                        const struct bionic_structors *structors)
    __attribute__((noreturn));

int main(int argc, char **argv, char **envp);

static const struct bionic_structors g_bionic_structors = {0, 0, 0, 0};

__attribute__((used)) static void _start_c(void *raw_args) {
    __libc_init(raw_args, (void (*)(void))0, main, &g_bionic_structors);
}

__asm__(
    ".globl _start\n"
    ".type _start, %function\n"
    "_start:\n"
    "  mov x29, #0\n"
    "  mov x30, #0\n"
    "  mov x0, sp\n"
    "  b _start_c\n"
);

/* ---- Linux 4.9 / AArch64 Binder UAPI definitions (LP64, protocol v8) ---- */

typedef uint64_t binder_size_t;
typedef uint64_t binder_uintptr_t;

#define _IOC(dir, type, nr, size) \
    (((uint32_t)(dir) << 30) | ((uint32_t)(size) << 16) | ((uint32_t)(type) << 8) | (uint32_t)(nr))
#define _IO(type, nr) _IOC(0U, (type), (nr), 0U)
#define _IOW(type, nr, t) _IOC(1U, (type), (nr), sizeof(t))
#define _IOR(type, nr, t) _IOC(2U, (type), (nr), sizeof(t))
#define _IOWR(type, nr, t) _IOC(3U, (type), (nr), sizeof(t))

#define B_PACK_CHARS(c1, c2, c3, c4) \
    ((((uint32_t)(c1)) << 24) | (((uint32_t)(c2)) << 16) | (((uint32_t)(c3)) << 8) | (uint32_t)(c4))
#define B_TYPE_LARGE 0x85U

enum {
    BINDER_TYPE_BINDER = B_PACK_CHARS('s', 'b', '*', B_TYPE_LARGE),
    BINDER_TYPE_WEAK_BINDER = B_PACK_CHARS('w', 'b', '*', B_TYPE_LARGE),
    BINDER_TYPE_HANDLE = B_PACK_CHARS('s', 'h', '*', B_TYPE_LARGE),
    BINDER_TYPE_WEAK_HANDLE = B_PACK_CHARS('w', 'h', '*', B_TYPE_LARGE),
    BINDER_TYPE_FD = B_PACK_CHARS('f', 'd', '*', B_TYPE_LARGE),
    BINDER_TYPE_FDA = B_PACK_CHARS('f', 'd', 'a', B_TYPE_LARGE),
    BINDER_TYPE_PTR = B_PACK_CHARS('p', 't', '*', B_TYPE_LARGE),
};

enum {
    FLAT_BINDER_FLAG_PRIORITY_MASK = 0xffU,
    FLAT_BINDER_FLAG_ACCEPTS_FDS = 0x100U,
};

enum {
    BINDER_BUFFER_FLAG_HAS_PARENT = 0x01U,
};

enum {
    TF_ONE_WAY = 0x01U,
    TF_STATUS_CODE = 0x08U,
    TF_ACCEPT_FDS = 0x10U,
};

struct binder_object_header {
    uint32_t type;
};

struct flat_binder_object {
    struct binder_object_header hdr;
    uint32_t flags;
    union {
        binder_uintptr_t binder;
        uint32_t handle;
    };
    binder_uintptr_t cookie;
};

struct binder_fd_object {
    struct binder_object_header hdr;
    uint32_t pad_flags;
    union {
        binder_uintptr_t pad_binder;
        uint32_t fd;
    };
    binder_uintptr_t cookie;
};

struct binder_buffer_object {
    struct binder_object_header hdr;
    uint32_t flags;
    binder_uintptr_t buffer;
    binder_size_t length;
    binder_size_t parent;
    binder_size_t parent_offset;
};

struct binder_fd_array_object {
    struct binder_object_header hdr;
    uint32_t pad;
    binder_size_t num_fds;
    binder_size_t parent;
    binder_size_t parent_offset;
};

struct binder_transaction_data {
    union {
        uint32_t handle;
        binder_uintptr_t ptr;
    } target;
    binder_uintptr_t cookie;
    uint32_t code;
    uint32_t flags;
    int32_t sender_pid;
    uint32_t sender_euid;
    binder_size_t data_size;
    binder_size_t offsets_size;
    union {
        struct {
            binder_uintptr_t buffer;
            binder_uintptr_t offsets;
        } ptr;
        uint8_t buf[8];
    } data;
};

struct binder_transaction_data_secctx {
    struct binder_transaction_data transaction_data;
    binder_uintptr_t secctx;
};

struct binder_transaction_data_sg {
    struct binder_transaction_data transaction_data;
    binder_size_t buffers_size;
};

struct binder_ptr_cookie {
    binder_uintptr_t ptr;
    binder_uintptr_t cookie;
};

struct binder_write_read {
    binder_size_t write_size;
    binder_size_t write_consumed;
    binder_uintptr_t write_buffer;
    binder_size_t read_size;
    binder_size_t read_consumed;
    binder_uintptr_t read_buffer;
};

struct binder_version {
    int32_t protocol_version;
};

#define BINDER_CURRENT_PROTOCOL_VERSION 8

#define BINDER_WRITE_READ _IOWR('b', 1, struct binder_write_read)
#define BINDER_SET_MAX_THREADS _IOW('b', 5, uint32_t)
#define BINDER_VERSION _IOWR('b', 9, struct binder_version)

#define BR_ERROR _IOR('r', 0, int32_t)
#define BR_OK _IO('r', 1)
#define BR_TRANSACTION _IOR('r', 2, struct binder_transaction_data)
#define BR_TRANSACTION_SEC_CTX _IOR('r', 2, struct binder_transaction_data_secctx)
#define BR_REPLY _IOR('r', 3, struct binder_transaction_data)
#define BR_DEAD_REPLY _IO('r', 5)
#define BR_TRANSACTION_COMPLETE _IO('r', 6)
#define BR_INCREFS _IOR('r', 7, struct binder_ptr_cookie)
#define BR_ACQUIRE _IOR('r', 8, struct binder_ptr_cookie)
#define BR_RELEASE _IOR('r', 9, struct binder_ptr_cookie)
#define BR_DECREFS _IOR('r', 10, struct binder_ptr_cookie)
#define BR_NOOP _IO('r', 12)
#define BR_SPAWN_LOOPER _IO('r', 13)
#define BR_FINISHED _IO('r', 14)
#define BR_DEAD_BINDER _IOR('r', 15, binder_uintptr_t)
#define BR_FAILED_REPLY _IO('r', 17)

#define BC_TRANSACTION _IOW('c', 0, struct binder_transaction_data)
#define BC_REPLY _IOW('c', 1, struct binder_transaction_data)
#define BC_FREE_BUFFER _IOW('c', 3, binder_uintptr_t)
#define BC_INCREFS _IOW('c', 4, uint32_t)
#define BC_ACQUIRE _IOW('c', 5, uint32_t)
#define BC_RELEASE _IOW('c', 6, uint32_t)
#define BC_DECREFS _IOW('c', 7, uint32_t)
#define BC_INCREFS_DONE _IOW('c', 8, struct binder_ptr_cookie)
#define BC_ACQUIRE_DONE _IOW('c', 9, struct binder_ptr_cookie)
#define BC_REGISTER_LOOPER _IO('c', 11)
#define BC_ENTER_LOOPER _IO('c', 12)
#define BC_TRANSACTION_SG _IOW('c', 17, struct binder_transaction_data_sg)
#define BC_REPLY_SG _IOW('c', 18, struct binder_transaction_data_sg)

/* ---- HIDL / Audio Constants ---- */

#define LOG_TAG "AudioHidlBridge"
#define ALOGI(fmt, ...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, fmt, ##__VA_ARGS__)
#define ALOGW(fmt, ...) __android_log_print(ANDROID_LOG_WARN, LOG_TAG, fmt, ##__VA_ARGS__)
#define ALOGE(fmt, ...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, fmt, ##__VA_ARGS__)

#define HWBINDER_MMAP_SIZE (1024U * 1024U)
#define MAX_LOOPER_THREADS 8
#define INITIAL_WORKERS 6

#define SM_HANDLE 0U
#define SM_TOKEN "android.hidl.manager@1.0::IServiceManager"
#define TX_SM_GET 1U
#define TX_SM_ADD 2U

#define TX_BASE_INTERFACE_CHAIN 256067662U
#define TX_BASE_DEBUG 256131655U
#define TX_BASE_INTERFACE_DESCRIPTOR 256136003U
#define TX_BASE_GET_HASH_CHAIN 256398152U
#define TX_BASE_SET_HAL_INSTRUMENTATION 256462420U
#define TX_BASE_PING 256921159U
#define TX_BASE_GET_DEBUG_INFO 257049926U
#define TX_BASE_NOTIFY_SYSPROPS_CHANGED 257120595U

/* HIDL audio transaction codes */
#define TX_DF_OPEN_DEVICE 1U
#define TX_DF_OPEN_PRIMARY_DEVICE 2U
#define TX_DEV_OPEN_OUTPUT_STREAM 9U
#define TX_DEV_OPEN_INPUT_STREAM 10U
#define TX_STREAM_IN_UPDATE_SINK_METADATA 29U
#define TX_STREAM_IN_SET_MIC_DIRECTION 34U
#define TX_STREAM_IN_SET_MIC_FIELD_DIM 35U
#define TX_STREAM_OUT_SET_CALLBACK 33U
#define TX_FXF_CREATE_EFFECT 3U
#define TX_FX_SET_CONFIG 1U
#define TX_FX_SET_CONFIG_REVERSE 10U

#define RESULT_NOT_SUPPORTED 4 /* V5_0::Result::NOT_SUPPORTED */

#define ALIGN4(x) (((x) + 3ULL) & ~3ULL)
#define ALIGN8(x) (((x) + 7ULL) & ~7ULL)

#define PROXY_MAGIC 0x4b393730U

typedef enum {
    KIND_DEVICES_FACTORY = 1,
    KIND_DEVICE,
    KIND_PRIMARY_DEVICE,
    KIND_STREAM_OUT,
    KIND_STREAM_IN,
    KIND_EFFECTS_FACTORY,
    KIND_EFFECT,
    KIND_STREAM_OUT_CALLBACK,
    KIND_EFFECT_BUF_CALLBACK,
} ProxyKind;

typedef struct ProxyObj {
    uint32_t magic;
    ProxyKind kind;
    uint32_t target_handle;
    int32_t strong_refs;
    int32_t weak_refs;
    int32_t in_flight;
    bool kernel_acquired;
    bool is_root;
    struct ProxyObj *next;
} ProxyObj;

struct hidl_string_wire {
    uint64_t buffer;
    uint32_t size;
    uint32_t owns;
};

struct hidl_vec_wire {
    uint64_t buffer;
    uint32_t size;
    uint32_t owns;
};

static int g_binder_fd = -1;
static void *g_mmap_base = MAP_FAILED;
static bionic_mutex_t g_proxy_lock;
static ProxyObj *g_proxies = NULL;
static _Atomic int32_t g_worker_count = 0;

static void binder_write_cmd(const void *cmd_buf, size_t cmd_len);
static int binder_transact_sg(uint32_t handle, uint32_t code, uint32_t flags,
                              const void *data, size_t data_size,
                              const binder_size_t *offsets, size_t offsets_size,
                              binder_size_t buffers_size,
                              struct binder_transaction_data *reply_out,
                              bool *got_reply_out);
static void looper_dispatch(const void *rbuf, size_t rlen);
static bool step_one_br_cmd(const uint8_t **cur_io, const uint8_t *end);

/* ---- Binder low-level I/O helpers ---- */

static int binder_ioctl_rw(struct binder_write_read *bwr) {
    int rc;
    do {
        rc = ioctl(g_binder_fd, (int)BINDER_WRITE_READ, bwr);
    } while (rc < 0 && errno == EINTR);
    return rc;
}

static void binder_acquire_handle(uint32_t handle) {
    uint32_t cmds[4] = {BC_INCREFS, handle, BC_ACQUIRE, handle};
    binder_write_cmd(cmds, sizeof(cmds));
}

static void binder_release_handle(uint32_t handle) {
    uint32_t cmds[4] = {BC_RELEASE, handle, BC_DECREFS, handle};
    binder_write_cmd(cmds, sizeof(cmds));
}

static void binder_free_buffer(binder_uintptr_t ptr) {
    struct __attribute__((packed)) {
        uint32_t cmd;
        binder_uintptr_t buf;
    } msg = {BC_FREE_BUFFER, ptr};
    binder_write_cmd(&msg, sizeof(msg));
}

static void binder_write_cmd(const void *cmd_buf, size_t cmd_len) {
    struct binder_write_read bwr;
    memset(&bwr, 0, sizeof(bwr));
    bwr.write_size = cmd_len;
    bwr.write_buffer = (binder_uintptr_t)cmd_buf;
    if (binder_ioctl_rw(&bwr) < 0) {
        ALOGE("binder_write_cmd ioctl failed errno=%d", errno);
    }
}

/* ---- Proxy registry ---- */

static ProxyObj *proxy_create(ProxyKind kind, uint32_t target_handle, bool is_root) {
    ProxyObj *p = (ProxyObj *)calloc(1, sizeof(ProxyObj));
    if (!p) return NULL;
    p->magic = PROXY_MAGIC;
    p->kind = kind;
    p->target_handle = target_handle;
    p->is_root = is_root;

    pthread_mutex_lock(&g_proxy_lock);
    p->next = g_proxies;
    g_proxies = p;
    pthread_mutex_unlock(&g_proxy_lock);
    return p;
}

static bool proxy_is_valid_locked(const ProxyObj *p) {
    for (ProxyObj *it = g_proxies; it; it = it->next) {
        if (it == p && it->magic == PROXY_MAGIC) return true;
    }
    return false;
}

static void proxy_maybe_detach_locked(ProxyObj *p, bool *destroy_out, uint32_t *handle_out) {
    *destroy_out = false;
    *handle_out = 0;
    if (p->kernel_acquired && p->in_flight == 0 &&
        p->strong_refs <= 0 && p->weak_refs <= 0 && !p->is_root) {
        ProxyObj **pp = &g_proxies;
        while (*pp) {
            if (*pp == p) {
                *pp = p->next;
                break;
            }
            pp = &(*pp)->next;
        }
        *handle_out = p->target_handle;
        p->magic = 0;
        *destroy_out = true;
    }
}

static ProxyObj *proxy_lookup_addref(uintptr_t ptr) {
    ProxyObj *p = (ProxyObj *)ptr;
    pthread_mutex_lock(&g_proxy_lock);
    if (!proxy_is_valid_locked(p)) {
        pthread_mutex_unlock(&g_proxy_lock);
        return NULL;
    }
    p->in_flight++;
    pthread_mutex_unlock(&g_proxy_lock);
    return p;
}

static void proxy_dropref(ProxyObj *p) {
    if (!p) return;
    bool destroy = false;
    uint32_t target_handle = 0;

    pthread_mutex_lock(&g_proxy_lock);
    if (proxy_is_valid_locked(p)) {
        if (p->in_flight > 0) p->in_flight--;
        proxy_maybe_detach_locked(p, &destroy, &target_handle);
    }
    pthread_mutex_unlock(&g_proxy_lock);

    if (destroy) {
        binder_release_handle(target_handle);
        free(p);
    }
}

static void proxy_on_br_refcmd(uint32_t cmd, const struct binder_ptr_cookie *pc) {
    ProxyObj *p = (ProxyObj *)(uintptr_t)pc->ptr;

    if (cmd == BR_INCREFS || cmd == BR_ACQUIRE) {
        struct __attribute__((packed)) {
            uint32_t bc;
            binder_uintptr_t ptr;
            binder_uintptr_t cookie;
        } done_cmd = {
            (cmd == BR_INCREFS) ? BC_INCREFS_DONE : BC_ACQUIRE_DONE,
            pc->ptr,
            pc->cookie,
        };
        pthread_mutex_lock(&g_proxy_lock);
        if (proxy_is_valid_locked(p)) {
            p->kernel_acquired = true;
            if (cmd == BR_INCREFS) {
                p->weak_refs++;
            } else {
                p->strong_refs++;
            }
        }
        pthread_mutex_unlock(&g_proxy_lock);
        binder_write_cmd(&done_cmd, sizeof(done_cmd));
        return;
    }

    /* BR_RELEASE or BR_DECREFS */
    bool destroy = false;
    uint32_t target_handle = 0;

    pthread_mutex_lock(&g_proxy_lock);
    if (proxy_is_valid_locked(p)) {
        if (cmd == BR_RELEASE) {
            p->strong_refs--;
        } else {
            p->weak_refs--;
        }
        proxy_maybe_detach_locked(p, &destroy, &target_handle);
    }
    pthread_mutex_unlock(&g_proxy_lock);

    if (destroy) {
        binder_release_handle(target_handle);
        free(p);
    }
}

/* ---- Parcel & SG Helpers ---- */

static size_t compute_sg_buffers_size(const uint8_t *data,
                                      const binder_size_t *offsets,
                                      size_t num_offsets) {
    size_t total = 0;
    for (size_t i = 0; i < num_offsets; i++) {
        const struct binder_object_header *hdr =
            (const struct binder_object_header *)(data + offsets[i]);
        if (hdr->type == BINDER_TYPE_PTR) {
            const struct binder_buffer_object *bbo =
                (const struct binder_buffer_object *)hdr;
            total += ALIGN8(bbo->length);
        }
    }
    return total;
}

static size_t write_iface_token(uint8_t *dst, const char *tok) {
    size_t len = strlen(tok) + 1;
    size_t padded = ALIGN4(len);
    memset(dst, 0, padded);
    memcpy(dst, tok, len);
    return padded;
}

static void fill_ptr_obj(struct binder_buffer_object *bbo,
                         uint32_t flags, const void *buf, size_t len,
                         size_t parent, size_t parent_offset) {
    bbo->hdr.type = BINDER_TYPE_PTR;
    bbo->flags = flags;
    bbo->buffer = (binder_uintptr_t)buf;
    bbo->length = len;
    bbo->parent = parent;
    bbo->parent_offset = parent_offset;
}

static void send_reply_impl(const void *data, size_t data_size,
                            const binder_size_t *offsets, size_t offsets_size,
                            uint32_t flags) {
    struct __attribute__((packed)) {
        uint32_t cmd;
        struct binder_transaction_data_sg tr_sg;
    } msg;
    memset(&msg, 0, sizeof(msg));
    msg.cmd = BC_REPLY_SG;
    msg.tr_sg.transaction_data.flags = flags;
    msg.tr_sg.transaction_data.data_size = data_size;
    msg.tr_sg.transaction_data.offsets_size = offsets_size;
    msg.tr_sg.transaction_data.data.ptr.buffer = (binder_uintptr_t)data;
    msg.tr_sg.transaction_data.data.ptr.offsets = (binder_uintptr_t)offsets;
    msg.tr_sg.buffers_size =
        compute_sg_buffers_size((const uint8_t *)data, offsets,
                                offsets_size / sizeof(binder_size_t));

    uint8_t rbuf[512];
    struct binder_write_read bwr;
    bool first = true;
    for (;;) {
        memset(&bwr, 0, sizeof(bwr));
        if (first) {
            bwr.write_size = sizeof(msg);
            bwr.write_buffer = (binder_uintptr_t)&msg;
            first = false;
        }
        bwr.read_size = sizeof(rbuf);
        bwr.read_buffer = (binder_uintptr_t)rbuf;
        if (binder_ioctl_rw(&bwr) < 0) {
            ALOGE("send_reply_impl ioctl failed errno=%d", errno);
            return;
        }
        const uint8_t *cur = rbuf;
        const uint8_t *end = rbuf + bwr.read_consumed;
        bool done = false;
        while (cur < end) {
            uint32_t cmd;
            if ((size_t)(end - cur) < sizeof(cmd)) break;
            memcpy(&cmd, cur, sizeof(cmd));
            if (cmd == BR_TRANSACTION_COMPLETE || cmd == BR_DEAD_REPLY || cmd == BR_FAILED_REPLY) {
                done = true;
                cur += sizeof(cmd);
            } else if (!step_one_br_cmd(&cur, end)) {
                break;
            }
        }
        if (done) return;
    }
}

static void send_simple_reply(const void *data, size_t data_size,
                              const binder_size_t *offsets, size_t offsets_size) {
    send_reply_impl(data, data_size, offsets, offsets_size, 0U);
}

static void send_status_reply(int32_t status_err) {
    send_reply_impl(&status_err, sizeof(status_err), NULL, 0, TF_STATUS_CODE);
}

/* ---- Interface Chain / Base HAL helpers ---- */

static size_t get_chain_strings(ProxyKind kind, const char *out[4]) {
    switch (kind) {
        case KIND_DEVICES_FACTORY:
            out[0] = "android.hardware.audio@5.0::IDevicesFactory";
            out[1] = "android.hidl.base@1.0::IBase";
            return 2;
        case KIND_PRIMARY_DEVICE:
            out[0] = "android.hardware.audio@5.0::IPrimaryDevice";
            out[1] = "android.hardware.audio@5.0::IDevice";
            out[2] = "android.hidl.base@1.0::IBase";
            return 3;
        case KIND_DEVICE:
            out[0] = "android.hardware.audio@5.0::IDevice";
            out[1] = "android.hidl.base@1.0::IBase";
            return 2;
        case KIND_STREAM_OUT:
            out[0] = "android.hardware.audio@5.0::IStreamOut";
            out[1] = "android.hardware.audio@5.0::IStream";
            out[2] = "android.hidl.base@1.0::IBase";
            return 3;
        case KIND_STREAM_IN:
            out[0] = "android.hardware.audio@5.0::IStreamIn";
            out[1] = "android.hardware.audio@5.0::IStream";
            out[2] = "android.hidl.base@1.0::IBase";
            return 3;
        case KIND_EFFECTS_FACTORY:
            out[0] = "android.hardware.audio.effect@5.0::IEffectsFactory";
            out[1] = "android.hidl.base@1.0::IBase";
            return 2;
        case KIND_EFFECT:
            out[0] = "android.hardware.audio.effect@5.0::IEffect";
            out[1] = "android.hidl.base@1.0::IBase";
            return 2;
        case KIND_STREAM_OUT_CALLBACK:
            out[0] = "android.hardware.audio@4.0::IStreamOutCallback";
            out[1] = "android.hidl.base@1.0::IBase";
            return 2;
        case KIND_EFFECT_BUF_CALLBACK:
            out[0] = "android.hardware.audio.effect@4.0::IEffectBufferProviderCallback";
            out[1] = "android.hidl.base@1.0::IBase";
            return 2;
        default:
            out[0] = "android.hidl.base@1.0::IBase";
            return 1;
    }
}

static void handle_ibase_direct(ProxyObj *p, uint32_t code) {
    if (code == TX_BASE_PING) {
        int32_t status = 0;
        send_simple_reply(&status, sizeof(status), NULL, 0);
        return;
    }

    if (code == TX_BASE_INTERFACE_DESCRIPTOR) {
        const char *chain[4];
        get_chain_strings(p->kind, chain);
        const char *desc = chain[0];
        struct hidl_string_wire str_hdr = {(uint64_t)(uintptr_t)desc, (uint32_t)strlen(desc), 0};

        uint8_t data[4 + sizeof(struct binder_buffer_object) * 2];
        binder_size_t offs[2] = {4, 4 + sizeof(struct binder_buffer_object)};
        memset(data, 0, sizeof(data));
        fill_ptr_obj((struct binder_buffer_object *)(data + offs[0]),
                     0, &str_hdr, sizeof(str_hdr), 0, 0);
        fill_ptr_obj((struct binder_buffer_object *)(data + offs[1]),
                     BINDER_BUFFER_FLAG_HAS_PARENT, desc, strlen(desc) + 1, 0, 0);
        send_simple_reply(data, sizeof(data), offs, sizeof(offs));
        return;
    }

    if (code == TX_BASE_INTERFACE_CHAIN) {
        const char *chain[4];
        size_t n = get_chain_strings(p->kind, chain);
        struct hidl_string_wire str_hdrs[4];
        for (size_t i = 0; i < n; i++) {
            str_hdrs[i].buffer = (uint64_t)(uintptr_t)chain[i];
            str_hdrs[i].size = (uint32_t)strlen(chain[i]);
            str_hdrs[i].owns = 0;
        }
        struct hidl_vec_wire vec_hdr = {(uint64_t)(uintptr_t)str_hdrs, (uint32_t)n, 0};

        uint8_t data[4 + sizeof(struct binder_buffer_object) * 6];
        binder_size_t offs[6];
        size_t num_offs = 2 + n;
        memset(data, 0, sizeof(data));

        offs[0] = 4;
        fill_ptr_obj((struct binder_buffer_object *)(data + offs[0]),
                     0, &vec_hdr, sizeof(vec_hdr), 0, 0);
        offs[1] = 4 + sizeof(struct binder_buffer_object);
        fill_ptr_obj((struct binder_buffer_object *)(data + offs[1]),
                     BINDER_BUFFER_FLAG_HAS_PARENT, str_hdrs, n * sizeof(struct hidl_string_wire),
                     0, 0);
        for (size_t i = 0; i < n; i++) {
            offs[2 + i] = 4 + sizeof(struct binder_buffer_object) * (2 + i);
            fill_ptr_obj((struct binder_buffer_object *)(data + offs[2 + i]),
                         BINDER_BUFFER_FLAG_HAS_PARENT, chain[i], strlen(chain[i]) + 1,
                         1, i * sizeof(struct hidl_string_wire));
        }
        size_t dsize = 4 + sizeof(struct binder_buffer_object) * num_offs;
        send_simple_reply(data, dsize, offs, num_offs * sizeof(binder_size_t));
        return;
    }

    if (code == TX_BASE_GET_HASH_CHAIN) {
        const char *chain[4];
        size_t n = get_chain_strings(p->kind, chain);
        uint8_t hashes[4 * 32];
        memset(hashes, 0, sizeof(hashes));
        struct hidl_vec_wire vec_hdr = {(uint64_t)(uintptr_t)hashes, (uint32_t)n, 0};

        uint8_t data[4 + sizeof(struct binder_buffer_object) * 2];
        binder_size_t offs[2] = {4, 4 + sizeof(struct binder_buffer_object)};
        memset(data, 0, sizeof(data));
        fill_ptr_obj((struct binder_buffer_object *)(data + offs[0]),
                     0, &vec_hdr, sizeof(vec_hdr), 0, 0);
        fill_ptr_obj((struct binder_buffer_object *)(data + offs[1]),
                     BINDER_BUFFER_FLAG_HAS_PARENT, hashes, n * 32, 0, 0);
        send_simple_reply(data, sizeof(data), offs, sizeof(offs));
        return;
    }
}

/* ---- Parcel translation helpers ---- */

static void rewrite_interface_token(uint8_t *data, size_t data_size, ProxyKind kind) {
    if (data_size == 0) return;
    size_t scan_max = data_size < 256 ? data_size : 256;
    size_t nul_pos = 0;
    while (nul_pos < scan_max && data[nul_pos] != '\0') nul_pos++;
    if (nul_pos >= scan_max) return;

    char *tok = (char *)data;
    if (strncmp(tok, "android.hardware.audio", 22) != 0) return;

    bool is_reverse = (kind == KIND_STREAM_OUT_CALLBACK || kind == KIND_EFFECT_BUF_CALLBACK);
    const char *from = is_reverse ? "@4.0::" : "@5.0::";
    const char *to = is_reverse ? "@5.0::" : "@4.0::";
    char *hit = strstr(tok, from);
    if (hit) memcpy(hit, to, 6);
}

static bool vendor_supports_primary_device(uint32_t handle) {
    uint8_t req[64];
    size_t req_len = write_iface_token(req, "android.hidl.base@1.0::IBase");
    struct binder_transaction_data reply;
    bool got_reply = false;
    bool is_primary = false;

    if (binder_transact_sg(handle, TX_BASE_INTERFACE_CHAIN, TF_ACCEPT_FDS,
                           req, req_len, NULL, 0, 0, &reply, &got_reply) == 0 && got_reply) {
        if (reply.data_size >= 4) {
            int32_t status;
            memcpy(&status, (const void *)(uintptr_t)reply.data.ptr.buffer, 4);
            if (status == 0 && reply.offsets_size >= 2 * sizeof(binder_size_t)) {
                const uint8_t *base = (const uint8_t *)(uintptr_t)reply.data.ptr.buffer;
                const binder_size_t *offs =
                    (const binder_size_t *)(uintptr_t)reply.data.ptr.offsets;
                size_t n = reply.offsets_size / sizeof(binder_size_t);
                for (size_t i = 0; i < n; i++) {
                    const struct binder_object_header *hdr =
                        (const struct binder_object_header *)(base + offs[i]);
                    if (hdr->type == BINDER_TYPE_PTR) {
                        const struct binder_buffer_object *bbo =
                            (const struct binder_buffer_object *)hdr;
                        const char *s = (const char *)(uintptr_t)bbo->buffer;
                        if (bbo->length > 14 && s && bbo->length < 256) {
                            /* Check C-string payloads */
                            if (s[bbo->length - 1] == '\0' && strstr(s, "IPrimaryDevice") != NULL) {
                                is_primary = true;
                                break;
                            }
                        }
                    }
                }
            }
        }
        binder_free_buffer(reply.data.ptr.buffer);
    }
    return is_primary;
}

/* Converts V5_0::SinkMetadata (64-byte RecordTrackMetadata) to V4_0 (8-byte). */
static void convert_sink_metadata_5_to_4(uint8_t *data, size_t data_size,
                                         binder_size_t *offsets, size_t *num_offsets_io,
                                         void **alloc_out) {
    size_t n = *num_offsets_io;
    if (n < 2) return;

    /* SinkMetadata is the last root BINDER_TYPE_PTR with length == 16 */
    ssize_t sink_idx = -1;
    for (ssize_t i = (ssize_t)n - 1; i >= 0; i--) {
        if (offsets[i] + sizeof(struct binder_buffer_object) > data_size) continue;
        struct binder_buffer_object *bbo = (struct binder_buffer_object *)(data + offsets[i]);
        if (bbo->hdr.type == BINDER_TYPE_PTR &&
            (bbo->flags & BINDER_BUFFER_FLAG_HAS_PARENT) == 0 &&
            bbo->length == 16) {
            sink_idx = i;
            break;
        }
    }
    if (sink_idx < 0) return;

    struct binder_buffer_object *sink_bbo =
        (struct binder_buffer_object *)(data + offsets[sink_idx]);
    uint32_t track_count = 0;
    memcpy(&track_count, (const uint8_t *)(uintptr_t)sink_bbo->buffer + 8, 4);
    if (track_count == 0 || track_count > 1024) return;

    ssize_t vec_idx = -1;
    for (size_t i = (size_t)sink_idx + 1; i < n; i++) {
        struct binder_buffer_object *bbo = (struct binder_buffer_object *)(data + offsets[i]);
        if (bbo->hdr.type == BINDER_TYPE_PTR &&
            (bbo->flags & BINDER_BUFFER_FLAG_HAS_PARENT) != 0 &&
            bbo->parent == (binder_size_t)sink_idx &&
            bbo->parent_offset == 0) {
            vec_idx = (ssize_t)i;
            break;
        }
    }
    if (vec_idx < 0) return;

    struct binder_buffer_object *vec_bbo =
        (struct binder_buffer_object *)(data + offsets[vec_idx]);
    if (vec_bbo->length != (binder_size_t)track_count * 64ULL) return;

    uint8_t *v4_tracks = (uint8_t *)malloc((size_t)track_count * 8U);
    if (!v4_tracks) return;
    const uint8_t *v5_tracks = (const uint8_t *)(uintptr_t)vec_bbo->buffer;
    for (uint32_t i = 0; i < track_count; i++) {
        memcpy(v4_tracks + (size_t)i * 8U, v5_tracks + (size_t)i * 64U, 8);
    }
    vec_bbo->buffer = (binder_uintptr_t)v4_tracks;
    vec_bbo->length = (binder_size_t)track_count * 8ULL;
    *alloc_out = v4_tracks;

    /* Drop child DeviceAddress hidl_string buffers whose parent is vec_idx */
    size_t *map = (size_t *)malloc(n * sizeof(size_t));
    if (!map) return;
    size_t write_idx = 0;
    for (size_t i = 0; i < n; i++) {
        struct binder_object_header *hdr =
            (struct binder_object_header *)(data + offsets[i]);
        bool drop = false;
        if (hdr->type == BINDER_TYPE_PTR) {
            struct binder_buffer_object *bbo = (struct binder_buffer_object *)hdr;
            if ((bbo->flags & BINDER_BUFFER_FLAG_HAS_PARENT) != 0 &&
                bbo->parent == (binder_size_t)vec_idx) {
                drop = true;
            }
        }
        if (drop) {
            map[i] = (size_t)-1;
        } else {
            map[i] = write_idx;
            if (write_idx != i) offsets[write_idx] = offsets[i];
            if (hdr->type == BINDER_TYPE_PTR) {
                struct binder_buffer_object *bbo = (struct binder_buffer_object *)hdr;
                if ((bbo->flags & BINDER_BUFFER_FLAG_HAS_PARENT) != 0 &&
                    bbo->parent < n && map[bbo->parent] != (size_t)-1) {
                    bbo->parent = map[bbo->parent];
                }
            } else if (hdr->type == BINDER_TYPE_FDA) {
                struct binder_fd_array_object *fda = (struct binder_fd_array_object *)hdr;
                if (fda->parent < n && map[fda->parent] != (size_t)-1) {
                    fda->parent = map[fda->parent];
                }
            }
            write_idx++;
        }
    }
    *num_offsets_io = write_idx;
    free(map);
}

static void collect_and_close_fds(const uint8_t *data, size_t data_size,
                                  const binder_size_t *offsets, size_t num_offsets,
                                  bool do_close, int *fds_out, size_t *fd_count_out,
                                  size_t max_fds) {
    size_t count = 0;
    for (size_t i = 0; i < num_offsets; i++) {
        if (offsets[i] + sizeof(struct binder_object_header) > data_size) continue;
        const struct binder_object_header *hdr =
            (const struct binder_object_header *)(data + offsets[i]);
        if (hdr->type == BINDER_TYPE_FD) {
            const struct binder_fd_object *fdo = (const struct binder_fd_object *)hdr;
            if (do_close) {
                close((int)fdo->fd);
            } else if (fds_out && count < max_fds) {
                fds_out[count++] = (int)fdo->fd;
            }
        } else if (hdr->type == BINDER_TYPE_FDA) {
            const struct binder_fd_array_object *fda = (const struct binder_fd_array_object *)hdr;
            if (fda->parent < num_offsets) {
                const struct binder_buffer_object *parent =
                    (const struct binder_buffer_object *)(data + offsets[fda->parent]);
                if (parent->hdr.type == BINDER_TYPE_PTR &&
                    fda->parent_offset + fda->num_fds * sizeof(int32_t) <= parent->length) {
                    const int32_t *arr =
                        (const int32_t *)((const uint8_t *)(uintptr_t)parent->buffer +
                                          fda->parent_offset);
                    for (binder_size_t j = 0; j < fda->num_fds; j++) {
                        if (do_close) {
                            close(arr[j]);
                        } else if (fds_out && count < max_fds) {
                            fds_out[count++] = arr[j];
                        }
                    }
                }
            }
        }
    }
    if (!do_close && fd_count_out) *fd_count_out = count;
}

static void wrap_handles_in_parcel(uint8_t *data, size_t data_size,
                                   const binder_size_t *offsets, size_t num_offsets,
                                   ProxyKind wrap_kind, bool check_primary_iface) {
    for (size_t i = 0; i < num_offsets; i++) {
        if (offsets[i] + sizeof(struct flat_binder_object) > data_size) continue;
        struct flat_binder_object *fbo = (struct flat_binder_object *)(data + offsets[i]);
        if (fbo->hdr.type != BINDER_TYPE_HANDLE) continue;

        uint32_t h = fbo->handle;
        binder_acquire_handle(h);

        ProxyKind final_kind = wrap_kind;
        if (check_primary_iface && wrap_kind == KIND_DEVICE) {
            if (vendor_supports_primary_device(h)) {
                final_kind = KIND_PRIMARY_DEVICE;
            }
        }

        ProxyObj *sub = proxy_create(final_kind, h, false);
        if (!sub) {
            binder_release_handle(h);
            continue;
        }
        fbo->hdr.type = BINDER_TYPE_BINDER;
        fbo->flags = 0x7fU | FLAT_BINDER_FLAG_ACCEPTS_FDS;
        fbo->binder = (binder_uintptr_t)sub;
        fbo->cookie = (binder_uintptr_t)sub;
    }
}

/* ---- Forward synchronous / oneway transaction to peer ---- */

static int binder_transact_sg(uint32_t handle, uint32_t code, uint32_t flags,
                              const void *data, size_t data_size,
                              const binder_size_t *offsets, size_t offsets_size,
                              binder_size_t buffers_size,
                              struct binder_transaction_data *reply_out,
                              bool *got_reply_out) {
    struct __attribute__((packed)) {
        uint32_t cmd;
        struct binder_transaction_data_sg tr_sg;
    } msg;
    memset(&msg, 0, sizeof(msg));
    msg.cmd = BC_TRANSACTION_SG;
    msg.tr_sg.transaction_data.target.handle = handle;
    msg.tr_sg.transaction_data.code = code;
    msg.tr_sg.transaction_data.flags = flags;
    msg.tr_sg.transaction_data.data_size = data_size;
    msg.tr_sg.transaction_data.offsets_size = offsets_size;
    msg.tr_sg.transaction_data.data.ptr.buffer = (binder_uintptr_t)data;
    msg.tr_sg.transaction_data.data.ptr.offsets = (binder_uintptr_t)offsets;
    msg.tr_sg.buffers_size = buffers_size;

    uint8_t rbuf[2048];
    struct binder_write_read bwr;
    bool first = true;
    *got_reply_out = false;

    for (;;) {
        memset(&bwr, 0, sizeof(bwr));
        if (first) {
            bwr.write_size = sizeof(msg);
            bwr.write_buffer = (binder_uintptr_t)&msg;
            first = false;
        }
        bwr.read_size = sizeof(rbuf);
        bwr.read_buffer = (binder_uintptr_t)rbuf;
        if (binder_ioctl_rw(&bwr) < 0) {
            ALOGE("binder_transact_sg ioctl failed errno=%d", errno);
            return -1;
        }

        const uint8_t *cur = rbuf;
        const uint8_t *end = rbuf + bwr.read_consumed;
        while (cur < end) {
            uint32_t cmd;
            memcpy(&cmd, cur, sizeof(cmd));
            if (cmd == BR_TRANSACTION_COMPLETE) {
                cur += sizeof(cmd);
                if (flags & TF_ONE_WAY) return 0;
            } else if (cmd == BR_REPLY) {
                cur += sizeof(cmd);
                if ((size_t)(end - cur) >= sizeof(*reply_out)) {
                    memcpy(reply_out, cur, sizeof(*reply_out));
                    *got_reply_out = true;
                    cur += sizeof(*reply_out);
                }
                /* Drain any remaining piggybacked commands cleanly before returning */
                if (cur < end) looper_dispatch(cur, (size_t)(end - cur));
                return 0;
            } else if (cmd == BR_DEAD_REPLY) {
                cur += sizeof(cmd);
                ALOGE("binder_transact_sg: BR_DEAD_REPLY for handle=%u code=%u", handle, code);
                if (cur < end) looper_dispatch(cur, (size_t)(end - cur));
                return -2;
            } else if (cmd == BR_FAILED_REPLY) {
                cur += sizeof(cmd);
                ALOGE("binder_transact_sg: BR_FAILED_REPLY for handle=%u code=%u", handle, code);
                if (cur < end) looper_dispatch(cur, (size_t)(end - cur));
                return -3;
            } else {
                /* Step ONE piggybacked command (e.g. BR_INCREFS/BR_TRANSACTION) without skipping BR_REPLY */
                if (!step_one_br_cmd(&cur, end)) break;
            }
        }
    }
}

static bool has_proxy_reply_wrapper(ProxyKind kind, uint32_t code,
                                    ProxyKind *out_kind, bool *check_primary) {
    *check_primary = false;
    if (kind == KIND_DEVICES_FACTORY && code == TX_DF_OPEN_DEVICE) {
        *out_kind = KIND_DEVICE;
        *check_primary = true;
        return true;
    }
    if (kind == KIND_DEVICES_FACTORY && code == TX_DF_OPEN_PRIMARY_DEVICE) {
        *out_kind = KIND_PRIMARY_DEVICE;
        return true;
    }
    if ((kind == KIND_DEVICE || kind == KIND_PRIMARY_DEVICE) && code == TX_DEV_OPEN_OUTPUT_STREAM) {
        *out_kind = KIND_STREAM_OUT;
        return true;
    }
    if ((kind == KIND_DEVICE || kind == KIND_PRIMARY_DEVICE) && code == TX_DEV_OPEN_INPUT_STREAM) {
        *out_kind = KIND_STREAM_IN;
        return true;
    }
    if (kind == KIND_EFFECTS_FACTORY && code == TX_FXF_CREATE_EFFECT) {
        *out_kind = KIND_EFFECT;
        return true;
    }
    return false;
}

static void handle_transaction(const struct binder_transaction_data *tr) {
    bool is_oneway = (tr->flags & TF_ONE_WAY) != 0;
    ProxyObj *p = proxy_lookup_addref((uintptr_t)tr->target.ptr);
    if (!p) {
        ALOGW("stale transaction for target=%llu code=%u",
              (unsigned long long)tr->target.ptr, tr->code);
        collect_and_close_fds((const uint8_t *)(uintptr_t)tr->data.ptr.buffer,
                              tr->data_size,
                              (const binder_size_t *)(uintptr_t)tr->data.ptr.offsets,
                              tr->offsets_size / sizeof(binder_size_t),
                              true, NULL, NULL, 0);
        if (!is_oneway) {
            send_status_reply(-32); /* DEAD_OBJECT / FAILED_TRANSACTION */
        }
        binder_free_buffer(tr->data.ptr.buffer);
        return;
    }

    /* Fast path: handle IBase metadata locally for clean 5.0<->4.0 identity */
    if (tr->code == TX_BASE_PING || tr->code == TX_BASE_INTERFACE_CHAIN ||
        tr->code == TX_BASE_INTERFACE_DESCRIPTOR || tr->code == TX_BASE_GET_HASH_CHAIN) {
        handle_ibase_direct(p, tr->code);
        binder_free_buffer(tr->data.ptr.buffer);
        proxy_dropref(p);
        return;
    }

    /* Fast path: 5.0-only IStreamIn methods return Result::NOT_SUPPORTED (4) */
    if (p->kind == KIND_STREAM_IN &&
        (tr->code == TX_STREAM_IN_SET_MIC_DIRECTION ||
         tr->code == TX_STREAM_IN_SET_MIC_FIELD_DIM)) {
        int32_t reply_words[2] = {0 /* Status::OK */, RESULT_NOT_SUPPORTED};
        send_simple_reply(reply_words, sizeof(reply_words), NULL, 0);
        binder_free_buffer(tr->data.ptr.buffer);
        proxy_dropref(p);
        return;
    }

    /* Copy request data & offsets for safe mutation before forwarding */
    uint8_t *req_data = NULL;
    binder_size_t *req_offs = NULL;
    size_t req_num_offs = tr->offsets_size / sizeof(binder_size_t);
    if (tr->data_size > 0) {
        req_data = (uint8_t *)malloc(tr->data_size);
        if (!req_data) goto fail_oom;
        memcpy(req_data, (const void *)(uintptr_t)tr->data.ptr.buffer, tr->data_size);
    }
    if (req_num_offs > 0) {
        req_offs = (binder_size_t *)malloc(tr->offsets_size);
        if (!req_offs) goto fail_oom;
        memcpy(req_offs, (const void *)(uintptr_t)tr->data.ptr.offsets, tr->offsets_size);
    }

    int in_fds[64];
    size_t in_fd_count = 0;
    collect_and_close_fds((const uint8_t *)(uintptr_t)tr->data.ptr.buffer,
                          tr->data_size,
                          (const binder_size_t *)(uintptr_t)tr->data.ptr.offsets,
                          req_num_offs, false, in_fds, &in_fd_count, 64);

    if (req_data) rewrite_interface_token(req_data, tr->data_size, p->kind);

    /* Wrap outgoing request callbacks if present */
    if (p->kind == KIND_STREAM_OUT && tr->code == TX_STREAM_OUT_SET_CALLBACK && req_offs) {
        wrap_handles_in_parcel(req_data, tr->data_size, req_offs, req_num_offs,
                               KIND_STREAM_OUT_CALLBACK, false);
    } else if (p->kind == KIND_EFFECT &&
               (tr->code == TX_FX_SET_CONFIG || tr->code == TX_FX_SET_CONFIG_REVERSE) &&
               req_offs) {
        wrap_handles_in_parcel(req_data, tr->data_size, req_offs, req_num_offs,
                               KIND_EFFECT_BUF_CALLBACK, false);
    }

    /* Convert V5_0::SinkMetadata -> V4_0::SinkMetadata on openInputStream & updateSinkMetadata */
    void *sink_v4_alloc = NULL;
    if (((p->kind == KIND_DEVICE || p->kind == KIND_PRIMARY_DEVICE) &&
         tr->code == TX_DEV_OPEN_INPUT_STREAM) ||
        (p->kind == KIND_STREAM_IN && tr->code == TX_STREAM_IN_UPDATE_SINK_METADATA)) {
        if (req_data && req_offs) {
            convert_sink_metadata_5_to_4(req_data, tr->data_size, req_offs,
                                         &req_num_offs, &sink_v4_alloc);
        }
    }

    size_t req_offs_size = req_num_offs * sizeof(binder_size_t);
    binder_size_t req_sg_size = compute_sg_buffers_size(req_data, req_offs, req_num_offs);

    struct binder_transaction_data v_reply;
    bool got_reply = false;
    int tx_rc = binder_transact_sg(p->target_handle, tr->code,
                                   is_oneway ? TF_ONE_WAY : TF_ACCEPT_FDS,
                                   req_data, tr->data_size, req_offs, req_offs_size,
                                   req_sg_size, &v_reply, &got_reply);

    free(sink_v4_alloc);
    free(req_data);
    free(req_offs);
    for (size_t i = 0; i < in_fd_count; i++) close(in_fds[i]);
    binder_free_buffer(tr->data.ptr.buffer);

    if (is_oneway) {
        proxy_dropref(p);
        return;
    }

    if (tx_rc == -2) {
        ALOGE("Vendor audio HAL died (BR_DEAD_REPLY); exiting for init restart");
        send_status_reply(-32);
        proxy_dropref(p);
        exit(1);
    }

    if (tx_rc != 0 || !got_reply) {
        send_status_reply(-22);
        proxy_dropref(p);
        return;
    }

    /* Forward vendor reply back to framework caller */
    size_t rep_num_offs = v_reply.offsets_size / sizeof(binder_size_t);
    uint8_t *rep_data = NULL;
    binder_size_t *rep_offs = NULL;
    if (v_reply.data_size > 0) {
        rep_data = (uint8_t *)malloc(v_reply.data_size);
        if (rep_data) memcpy(rep_data, (const void *)(uintptr_t)v_reply.data.ptr.buffer, v_reply.data_size);
    }
    if (rep_num_offs > 0) {
        rep_offs = (binder_size_t *)malloc(v_reply.offsets_size);
        if (rep_offs) memcpy(rep_offs, (const void *)(uintptr_t)v_reply.data.ptr.offsets, v_reply.offsets_size);
    }

    int rep_fds[64];
    size_t rep_fd_count = 0;
    collect_and_close_fds((const uint8_t *)(uintptr_t)v_reply.data.ptr.buffer,
                          v_reply.data_size,
                          (const binder_size_t *)(uintptr_t)v_reply.data.ptr.offsets,
                          rep_num_offs, false, rep_fds, &rep_fd_count, 64);

    ProxyKind wrap_kind = KIND_DEVICE;
    bool check_primary = false;
    if (rep_data && rep_offs &&
        has_proxy_reply_wrapper(p->kind, tr->code, &wrap_kind, &check_primary)) {
        wrap_handles_in_parcel(rep_data, v_reply.data_size, rep_offs, rep_num_offs,
                               wrap_kind, check_primary);
    }

    send_simple_reply(rep_data, v_reply.data_size, rep_offs, v_reply.offsets_size);

    free(rep_data);
    free(rep_offs);
    for (size_t i = 0; i < rep_fd_count; i++) close(rep_fds[i]);
    binder_free_buffer(v_reply.data.ptr.buffer);
    proxy_dropref(p);
    return;

fail_oom:
    free(req_data);
    free(req_offs);
    if (!is_oneway) {
        send_status_reply(-12);
    }
    binder_free_buffer(tr->data.ptr.buffer);
    proxy_dropref(p);
}

/* ---- Thread pool & looper ---- */

static void *worker_thread_entry(void *arg) {
    bool from_driver = (uintptr_t)arg != 0;
    uint32_t reg_cmd = from_driver ? BC_REGISTER_LOOPER : BC_ENTER_LOOPER;
    uint8_t rbuf[2048];
    struct binder_write_read bwr;
    bool first = true;

    for (;;) {
        memset(&bwr, 0, sizeof(bwr));
        if (first) {
            bwr.write_size = sizeof(reg_cmd);
            bwr.write_buffer = (binder_uintptr_t)&reg_cmd;
            first = false;
        }
        bwr.read_size = sizeof(rbuf);
        bwr.read_buffer = (binder_uintptr_t)rbuf;
        if (binder_ioctl_rw(&bwr) < 0) {
            ALOGE("worker looper ioctl failed errno=%d", errno);
            break;
        }
        if (bwr.read_consumed > 0) {
            looper_dispatch(rbuf, bwr.read_consumed);
        }
    }
    return NULL;
}

static void maybe_spawn_worker(bool from_driver) {
    int32_t cur = atomic_load(&g_worker_count);
    if (cur >= MAX_LOOPER_THREADS) return;
    if (!atomic_compare_exchange_strong(&g_worker_count, &cur, cur + 1)) return;
    bionic_pthread_t tid = 0;
    if (pthread_create(&tid, NULL, worker_thread_entry, (void *)(uintptr_t)from_driver) == 0) {
        pthread_detach(tid);
    } else {
        atomic_fetch_sub(&g_worker_count, 1);
    }
}

static bool step_one_br_cmd(const uint8_t **cur_io, const uint8_t *end) {
    const uint8_t *cur = *cur_io;
    uint32_t cmd;
    if ((size_t)(end - cur) < sizeof(cmd)) return false;
    memcpy(&cmd, cur, sizeof(cmd));
    cur += sizeof(cmd);

    if (cmd == BR_NOOP || cmd == BR_TRANSACTION_COMPLETE || cmd == BR_FINISHED) {
        *cur_io = cur;
        return true;
    }
    if (cmd == BR_SPAWN_LOOPER) {
        *cur_io = cur;
        maybe_spawn_worker(true);
        return true;
    }
    if (cmd == BR_INCREFS || cmd == BR_ACQUIRE ||
        cmd == BR_RELEASE || cmd == BR_DECREFS) {
        struct binder_ptr_cookie pc;
        if ((size_t)(end - cur) < sizeof(pc)) return false;
        memcpy(&pc, cur, sizeof(pc));
        *cur_io = cur + sizeof(pc);
        proxy_on_br_refcmd(cmd, &pc);
        return true;
    }
    if (cmd == BR_TRANSACTION) {
        struct binder_transaction_data tr;
        if ((size_t)(end - cur) < sizeof(tr)) return false;
        memcpy(&tr, cur, sizeof(tr));
        *cur_io = cur + sizeof(tr);
        handle_transaction(&tr);
        return true;
    }
    if (cmd == BR_TRANSACTION_SEC_CTX) {
        struct binder_transaction_data_secctx tr_sec;
        if ((size_t)(end - cur) < sizeof(tr_sec)) return false;
        memcpy(&tr_sec, cur, sizeof(tr_sec));
        *cur_io = cur + sizeof(tr_sec);
        handle_transaction(&tr_sec.transaction_data);
        return true;
    }
    if (cmd == BR_ERROR) {
        int32_t err = 0;
        if ((size_t)(end - cur) < sizeof(err)) return false;
        memcpy(&err, cur, sizeof(err));
        *cur_io = cur + sizeof(err);
        ALOGW("looper BR_ERROR %d", err);
        return true;
    }
    if (cmd == BR_DEAD_BINDER) {
        binder_uintptr_t cookie = 0;
        if ((size_t)(end - cur) < sizeof(cookie)) return false;
        memcpy(&cookie, cur, sizeof(cookie));
        *cur_io = cur + sizeof(cookie);
        return true;
    }
    ALOGW("unhandled binder return cmd=0x%08x", cmd);
    return false;
}

static void looper_dispatch(const void *rbuf, size_t rlen) {
    const uint8_t *cur = (const uint8_t *)rbuf;
    const uint8_t *end = cur + rlen;
    while (cur < end) {
        if (!step_one_br_cmd(&cur, end)) break;
    }
}

/* ---- hwservicemanager client calls ---- */

static int sm_get(const char *fq_name, const char *inst_name, uint32_t *handle_out) {
    struct hidl_string_wire fq_hdr = {(uint64_t)(uintptr_t)fq_name, (uint32_t)strlen(fq_name), 0};
    struct hidl_string_wire in_hdr = {(uint64_t)(uintptr_t)inst_name, (uint32_t)strlen(inst_name), 0};

    uint8_t data[48 + sizeof(struct binder_buffer_object) * 4];
    size_t pos = write_iface_token(data, SM_TOKEN);
    binder_size_t offs[4];

    for (size_t i = 0; i < 4; i++) {
        offs[i] = pos + i * sizeof(struct binder_buffer_object);
    }
    fill_ptr_obj((struct binder_buffer_object *)(data + offs[0]), 0,
                 &fq_hdr, sizeof(fq_hdr), 0, 0);
    fill_ptr_obj((struct binder_buffer_object *)(data + offs[1]), BINDER_BUFFER_FLAG_HAS_PARENT,
                 fq_name, strlen(fq_name) + 1, 0, 0);
    fill_ptr_obj((struct binder_buffer_object *)(data + offs[2]), 0,
                 &in_hdr, sizeof(in_hdr), 0, 0);
    fill_ptr_obj((struct binder_buffer_object *)(data + offs[3]), BINDER_BUFFER_FLAG_HAS_PARENT,
                 inst_name, strlen(inst_name) + 1, 2, 0);

    size_t dsize = pos + sizeof(struct binder_buffer_object) * 4;
    binder_size_t sg = compute_sg_buffers_size(data, offs, 4);

    struct binder_transaction_data reply;
    bool got_reply = false;
    if (binder_transact_sg(SM_HANDLE, TX_SM_GET, TF_ACCEPT_FDS,
                           data, dsize, offs, sizeof(offs), sg,
                           &reply, &got_reply) != 0 || !got_reply) {
        return -1;
    }

    int rc = -1;
    if (reply.data_size >= 4 && reply.offsets_size >= sizeof(binder_size_t)) {
        int32_t status = -1;
        memcpy(&status, (const void *)(uintptr_t)reply.data.ptr.buffer, 4);
        const binder_size_t *roffs = (const binder_size_t *)(uintptr_t)reply.data.ptr.offsets;
        if (status == 0 && roffs[0] + sizeof(struct flat_binder_object) <= reply.data_size) {
            const struct flat_binder_object *fbo =
                (const struct flat_binder_object *)((const uint8_t *)(uintptr_t)reply.data.ptr.buffer + roffs[0]);
            if (fbo->hdr.type == BINDER_TYPE_HANDLE) {
                binder_acquire_handle(fbo->handle);
                *handle_out = fbo->handle;
                rc = 0;
            }
        }
    }
    binder_free_buffer(reply.data.ptr.buffer);
    return rc;
}

static int sm_add(const char *inst_name, ProxyObj *service) {
    struct hidl_string_wire in_hdr = {(uint64_t)(uintptr_t)inst_name, (uint32_t)strlen(inst_name), 0};

    uint8_t data[48 + sizeof(struct binder_buffer_object) * 2 + sizeof(struct flat_binder_object)];
    size_t pos = write_iface_token(data, SM_TOKEN);
    binder_size_t offs[3];

    offs[0] = pos;
    offs[1] = pos + sizeof(struct binder_buffer_object);
    offs[2] = pos + sizeof(struct binder_buffer_object) * 2;

    fill_ptr_obj((struct binder_buffer_object *)(data + offs[0]), 0,
                 &in_hdr, sizeof(in_hdr), 0, 0);
    fill_ptr_obj((struct binder_buffer_object *)(data + offs[1]), BINDER_BUFFER_FLAG_HAS_PARENT,
                 inst_name, strlen(inst_name) + 1, 0, 0);

    struct flat_binder_object *fbo = (struct flat_binder_object *)(data + offs[2]);
    memset(fbo, 0, sizeof(*fbo));
    fbo->hdr.type = BINDER_TYPE_BINDER;
    fbo->flags = 0x7fU | FLAT_BINDER_FLAG_ACCEPTS_FDS;
    fbo->binder = (binder_uintptr_t)service;
    fbo->cookie = (binder_uintptr_t)service;

    size_t dsize = offs[2] + sizeof(struct flat_binder_object);
    binder_size_t sg = compute_sg_buffers_size(data, offs, 3);

    struct binder_transaction_data reply;
    bool got_reply = false;
    if (binder_transact_sg(SM_HANDLE, TX_SM_ADD, TF_ACCEPT_FDS,
                           data, dsize, offs, sizeof(offs), sg,
                           &reply, &got_reply) != 0 || !got_reply) {
        return -1;
    }

    int rc = -1;
    if (reply.data_size >= 5) {
        const uint8_t *rb = (const uint8_t *)(uintptr_t)reply.data.ptr.buffer;
        int32_t status = -1;
        memcpy(&status, rb, 4);
        if (status == 0 && rb[4] != 0) rc = 0;
    }
    binder_free_buffer(reply.data.ptr.buffer);
    return rc;
}

int main(int argc, char **argv, char **envp) {
    (void)argc;
    (void)argv;
    (void)envp;

    pthread_mutex_init(&g_proxy_lock, NULL);

    g_binder_fd = open("/dev/hwbinder", O_RDWR | O_CLOEXEC);
    if (g_binder_fd < 0) {
        ALOGE("open /dev/hwbinder failed errno=%d", errno);
        return 1;
    }

    struct binder_version ver = {0};
    if (ioctl(g_binder_fd, (int)BINDER_VERSION, &ver) < 0 ||
        ver.protocol_version != BINDER_CURRENT_PROTOCOL_VERSION) {
        ALOGE("unexpected binder version=%d errno=%d", ver.protocol_version, errno);
        return 1;
    }

    uint32_t max_threads = MAX_LOOPER_THREADS;
    if (ioctl(g_binder_fd, (int)BINDER_SET_MAX_THREADS, &max_threads) < 0) {
        ALOGW("BINDER_SET_MAX_THREADS failed errno=%d", errno);
    }

    g_mmap_base = mmap(NULL, HWBINDER_MMAP_SIZE, PROT_READ, MAP_PRIVATE, g_binder_fd, 0);
    if (g_mmap_base == MAP_FAILED) {
        ALOGE("mmap /dev/hwbinder failed errno=%d", errno);
        return 1;
    }

    /* Wait up to 30s for vendor android.hardware.audio@4.0::IDevicesFactory/default */
    uint32_t dev_factory_handle = 0;
    bool dev_ok = false;
    for (int i = 0; i < 120; i++) {
        if (sm_get("android.hardware.audio@4.0::IDevicesFactory", "default",
                   &dev_factory_handle) == 0) {
            dev_ok = true;
            break;
        }
        usleep(250000);
    }
    if (!dev_ok) {
        ALOGE("timed out waiting for android.hardware.audio@4.0::IDevicesFactory/default");
        return 1;
    }
    ALOGI("bound vendor IDevicesFactory@4.0 handle=%u", dev_factory_handle);

    /* Wait up to 5s for vendor android.hardware.audio.effect@4.0::IEffectsFactory/default */
    uint32_t fx_factory_handle = 0;
    bool fx_ok = false;
    for (int i = 0; i < 20; i++) {
        if (sm_get("android.hardware.audio.effect@4.0::IEffectsFactory", "default",
                   &fx_factory_handle) == 0) {
            fx_ok = true;
            break;
        }
        usleep(250000);
    }
    if (fx_ok) {
        ALOGI("bound vendor IEffectsFactory@4.0 handle=%u", fx_factory_handle);
    } else {
        ALOGW("IEffectsFactory@4.0 not available; continuing with IDevicesFactory@5.0 only");
    }

    ProxyObj *dev_proxy = proxy_create(KIND_DEVICES_FACTORY, dev_factory_handle, true);
    ProxyObj *fx_proxy = fx_ok ? proxy_create(KIND_EFFECTS_FACTORY, fx_factory_handle, true) : NULL;
    if (!dev_proxy) return 1;

    /* Spawn worker pool before sm_add so hwservicemanager callbacks never starve */
    for (int i = 0; i < INITIAL_WORKERS; i++) {
        maybe_spawn_worker(false);
    }

    if (sm_add("default", dev_proxy) != 0) {
        ALOGE("failed to register android.hardware.audio@5.0::IDevicesFactory/default");
        return 1;
    }
    ALOGI("registered android.hardware.audio@5.0::IDevicesFactory/default");

    if (fx_proxy) {
        if (sm_add("default", fx_proxy) != 0) {
            ALOGW("failed to register android.hardware.audio.effect@5.0::IEffectsFactory/default");
        } else {
            ALOGI("registered android.hardware.audio.effect@5.0::IEffectsFactory/default");
        }
    }

    uint32_t enter_cmd = BC_ENTER_LOOPER;
    uint8_t rbuf[2048];
    struct binder_write_read bwr;
    bool first = true;
    for (;;) {
        memset(&bwr, 0, sizeof(bwr));
        if (first) {
            bwr.write_size = sizeof(enter_cmd);
            bwr.write_buffer = (binder_uintptr_t)&enter_cmd;
            first = false;
        }
        bwr.read_size = sizeof(rbuf);
        bwr.read_buffer = (binder_uintptr_t)rbuf;
        if (binder_ioctl_rw(&bwr) < 0) {
            ALOGE("main looper ioctl failed errno=%d", errno);
            break;
        }
        if (bwr.read_consumed > 0) {
            looper_dispatch(rbuf, bwr.read_consumed);
        }
    }
    return 0;
}
