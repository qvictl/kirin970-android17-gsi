/*
 * Copyright (C) 2026 Kirin 970 Android 17 GSI Project
 * SPDX-License-Identifier: Apache-2.0
 *
 * Out-of-process /dev/hwbinder bridge translating Android 17 framework
 * android.hardware.radio@1.4::IRadio (/slot1, /slot2) calls to stock vendor
 * android.hardware.radio@1.1::IRadio (/slot1, /slot2) services, and upgrading
 * @1.0/@1.1 IRadioResponse & IRadioIndication callbacks back to @1.4.
 *
 * Intentionally omits @1.0/@1.1 from the bridge's IRadio interfaceChain() so
 * hwservicemanager keeps vendor rild's @1.1::IRadio entries intact while Android 17
 * telephony binds to the bridge's @1.4::IRadio/slot1 and slot2 instances.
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
#define INT32_MAX_VAL 0x7fffffff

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
extern void *malloc(size_t size);
extern void *calloc(size_t nmemb, size_t size);
extern void *realloc(void *ptr, size_t size);
extern void free(void *ptr);
extern void *memcpy(void *dest, const void *src, size_t n);
extern void *memset(void *s, int c, size_t n);
extern size_t strlen(const char *s);
extern int strcmp(const char *s1, const char *s2);
extern int strncmp(const char *s1, const char *s2, size_t n);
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

struct binder_buffer_object {
    struct binder_object_header hdr;
    uint32_t flags;
    binder_uintptr_t buffer;
    binder_size_t length;
    binder_size_t parent;
    binder_size_t parent_offset;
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
#define BR_NOOP _IO('r', 12)
#define BR_SPAWN_LOOPER _IO('r', 13)
#define BR_FINISHED _IO('r', 14)
#define BR_DEAD_BINDER _IOR('r', 15, binder_uintptr_t)
#define BR_TRANSACTION _IOR('r', 2, struct binder_transaction_data)
#define BR_TRANSACTION_SEC_CTX _IOR('r', 2, struct binder_transaction_data_secctx)
#define BR_REPLY _IOR('r', 3, struct binder_transaction_data)
#define BR_DEAD_REPLY _IO('r', 5)
#define BR_TRANSACTION_COMPLETE _IO('r', 6)
#define BR_INCREFS _IOR('r', 7, struct binder_ptr_cookie)
#define BR_ACQUIRE _IOR('r', 8, struct binder_ptr_cookie)
#define BR_RELEASE _IOR('r', 9, struct binder_ptr_cookie)
#define BR_DECREFS _IOR('r', 10, struct binder_ptr_cookie)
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

/* ---- Logging & HIDL Constants ---- */

#define LOG_TAG "RadioHidlBridge"
#define ALOGI(fmt, ...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, fmt, ##__VA_ARGS__)
#define ALOGW(fmt, ...) __android_log_print(ANDROID_LOG_WARN, LOG_TAG, fmt, ##__VA_ARGS__)
#define ALOGE(fmt, ...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, fmt, ##__VA_ARGS__)

#define HWBINDER_MMAP_SIZE (2U * 1024U * 1024U)
#define MAX_LOOPER_THREADS 8
#define INITIAL_WORKERS 6

#define SM_HANDLE 0U
#define SM_TOKEN "android.hidl.manager@1.0::IServiceManager"
#define TX_SM_GET 1U
#define TX_SM_ADD 2U

#define TX_BASE_INTERFACE_CHAIN 256067662U
#define TX_BASE_INTERFACE_DESCRIPTOR 256136003U
#define TX_BASE_GET_HASH_CHAIN 256398152U
#define TX_BASE_PING 256921159U

#define TOK_RADIO_1_0 "android.hardware.radio@1.0::IRadio"
#define TOK_RADIO_RESP_1_0 "android.hardware.radio@1.0::IRadioResponse"
#define TOK_RADIO_RESP_1_1 "android.hardware.radio@1.1::IRadioResponse"
#define TOK_RADIO_RESP_1_2 "android.hardware.radio@1.2::IRadioResponse"
#define TOK_RADIO_RESP_1_3 "android.hardware.radio@1.3::IRadioResponse"
#define TOK_RADIO_RESP_1_4 "android.hardware.radio@1.4::IRadioResponse"
#define TOK_RADIO_IND_1_0 "android.hardware.radio@1.0::IRadioIndication"
#define TOK_RADIO_IND_1_4 "android.hardware.radio@1.4::IRadioIndication"
#define TOK_HW_RADIO_IMS_1_0 "vendor.huawei.hardware.radio.ims@1.0::IRadioIms"
#define TOK_HW_RADIO_IMS_RESP_1_0 "vendor.huawei.hardware.radio.ims@1.0::IRadioImsResponse"
#define TOK_HW_RADIO_IMS_IND_1_0 "vendor.huawei.hardware.radio.ims@1.0::IRadioImsIndication"

/* IRadio 1.0..1.4 transaction codes */
#define TX_RADIO_SET_RESPONSE_FUNCTIONS 1U
#define TX_RADIO_DIAL 11U
#define TX_RADIO_HANGUP 13U
#define TX_RADIO_HANGUP_WAITING_OR_BG 14U
#define TX_RADIO_HANGUP_FG_RESUME_BG 15U
#define TX_RADIO_SWITCH_WAITING_OR_HOLDING 16U
#define TX_RADIO_REJECT_CALL 18U
#define TX_RADIO_GET_LAST_CALL_FAIL_CAUSE 19U
#define TX_RADIO_GET_SIGNAL_STRENGTH 20U
#define TX_RADIO_SEND_DTMF 25U
#define TX_RADIO_SETUP_DATA_CALL 28U
#define TX_RADIO_ICC_IO_FOR_APP 29U
#define TX_RADIO_ACCEPT_CALL 39U
#define TX_RADIO_DEACTIVATE_DATA_CALL 40U
#define TX_RADIO_START_DTMF 48U
#define TX_RADIO_STOP_DTMF 49U
#define TX_RADIO_SET_MUTE 52U
#define TX_RADIO_SET_PREF_NW_TYPE 65U
#define TX_RADIO_GET_PREF_NW_TYPE 66U
#define TX_RADIO_SET_INITIAL_ATTACH_APN 102U
#define TX_RADIO_SEND_IMS_SMS 104U
#define TX_RADIO_SET_DATA_PROFILE 117U
#define TX_RADIO_SET_INDICATION_FILTER 128U
#define TX_RADIO_RESPONSE_ACK 130U

#define TX_RADIO_START_NETWORK_SCAN_1_2 137U
#define TX_RADIO_SET_INDICATION_FILTER_1_2 138U
#define TX_RADIO_SET_SIGNAL_STRENGTH_CRITERIA 139U
#define TX_RADIO_SET_LINK_CAP_CRITERIA 140U
#define TX_RADIO_SETUP_DATA_CALL_1_2 141U
#define TX_RADIO_DEACTIVATE_DATA_CALL_1_2 142U
#define TX_RADIO_SET_SYS_SEL_CHANNELS 143U
#define TX_RADIO_ENABLE_MODEM 144U
#define TX_RADIO_GET_MODEM_STACK_STATUS 145U
#define TX_RADIO_SETUP_DATA_CALL_1_4 146U
#define TX_RADIO_SET_INITIAL_ATTACH_APN_1_4 147U
#define TX_RADIO_SET_DATA_PROFILE_1_4 148U
#define TX_RADIO_EMERGENCY_DIAL_1_4 149U
#define TX_RADIO_START_NETWORK_SCAN_1_4 150U
#define TX_RADIO_GET_PREF_NW_TYPE_BITMAP 151U
#define TX_RADIO_SET_PREF_NW_TYPE_BITMAP 152U
#define TX_RADIO_SET_ALLOWED_CARRIERS_1_4 153U
#define TX_RADIO_GET_ALLOWED_CARRIERS_1_4 154U
#define TX_RADIO_GET_SIGNAL_STRENGTH_1_4 155U

/* IRadioResponse 1.0..1.4 transaction codes */
#define TX_RESP_GET_ICC_CARD_STATUS 1U
#define TX_RESP_GET_CURRENT_CALLS 9U
#define TX_RESP_DIAL 10U
#define TX_RESP_HANGUP 12U
#define TX_RESP_HANGUP_WAITING_OR_BG 13U
#define TX_RESP_HANGUP_FG_RESUME_BG 14U
#define TX_RESP_SWITCH_WAITING_OR_HOLDING 15U
#define TX_RESP_REJECT_CALL 17U
#define TX_RESP_GET_LAST_CALL_FAIL_CAUSE 18U
#define TX_RESP_GET_SIGNAL_STRENGTH 19U
#define TX_RESP_GET_VOICE_REG_STATE 20U
#define TX_RESP_GET_DATA_REG_STATE 21U
#define TX_RESP_SEND_DTMF 24U
#define TX_RESP_SETUP_DATA_CALL 27U
#define TX_RESP_ICC_IO_FOR_APP 28U
#define TX_RESP_ACCEPT_CALL 38U
#define TX_RESP_START_DTMF 47U
#define TX_RESP_STOP_DTMF 48U
#define TX_RESP_SET_MUTE 51U
#define TX_RESP_GET_DATA_CALL_LIST 54U
#define TX_RESP_SET_PREF_NW_TYPE 64U
#define TX_RESP_GET_PREF_NW_TYPE 65U
#define TX_RESP_GET_CELL_INFO_LIST 99U
#define TX_RESP_GET_IMS_REG_STATE 102U
#define TX_RESP_SET_SIM_CARD_POWER 128U

#define TX_RESP_SET_SIM_CARD_POWER_1_1 131U
#define TX_RESP_START_NETWORK_SCAN_1_1 132U
#define TX_RESP_SET_SIGNAL_STRENGTH_CRITERIA_1_2 138U
#define TX_RESP_SET_LINK_CAP_CRITERIA_1_2 139U
#define TX_RESP_GET_CURRENT_CALLS_1_2 140U
#define TX_RESP_GET_VOICE_REG_STATE_1_2 142U
#define TX_RESP_SET_SYS_SEL_CHANNELS_1_3 144U
#define TX_RESP_ENABLE_MODEM_1_3 145U
#define TX_RESP_GET_MODEM_STACK_STATUS_1_3 146U
#define TX_RESP_EMERGENCY_DIAL_1_4 147U
#define TX_RESP_START_NETWORK_SCAN_1_4 148U
#define TX_RESP_GET_CELL_INFO_LIST_1_4 149U
#define TX_RESP_GET_DATA_REG_STATE_1_4 150U
#define TX_RESP_GET_ICC_CARD_STATUS_1_4 151U
#define TX_RESP_GET_PREF_NW_TYPE_BITMAP_1_4 152U
#define TX_RESP_SET_PREF_NW_TYPE_BITMAP_1_4 153U
#define TX_RESP_GET_DATA_CALL_LIST_1_4 154U
#define TX_RESP_SETUP_DATA_CALL_1_4 155U
#define TX_RESP_SET_ALLOWED_CARRIERS_1_4 156U
#define TX_RESP_GET_ALLOWED_CARRIERS_1_4 157U
#define TX_RESP_GET_SIGNAL_STRENGTH_1_4 158U

/* IRadioIndication 1.0..1.4 transaction codes */
#define TX_IND_CALL_STATE_CHANGED 2U
#define TX_IND_CURRENT_SIGNAL_STRENGTH 9U
#define TX_IND_DATA_CALL_LIST_CHANGED 10U
#define TX_IND_SIM_STATUS_CHANGED 19U
#define TX_IND_CELL_INFO_LIST 35U

/* vendor.huawei.hardware.radio.ims@1.0 transaction codes */
#define TX_IMS_SET_RESPONSE_FUNCTIONS 1U
#define TX_IMS_RESPONSE_ACK 2U
#define TX_IMS_HANGUP 3U
#define TX_IMS_SWITCH_WAITING_OR_HOLDING 5U
#define TX_IMS_HANGUP_FG_RESUME_BG 6U
#define TX_IMS_HANGUP_WAITING_OR_BG 7U
#define TX_IMS_REJECT_CALL 10U
#define TX_IMS_SEND_DTMF 11U
#define TX_IMS_START_DTMF 12U
#define TX_IMS_STOP_DTMF 13U
#define TX_IMS_SET_MUTE 14U
#define TX_IMS_GET_CURRENT_IMS_CALLS 18U
#define TX_IMS_GET_LAST_IMS_CALL_FAIL_CAUSE 19U
#define TX_IMS_ACCEPT_CALL 20U

#define TX_IMS_RESP_HANGUP 1U
#define TX_IMS_RESP_SWITCH_WAITING_OR_HOLDING 3U
#define TX_IMS_RESP_HANGUP_FG_RESUME_BG 4U
#define TX_IMS_RESP_HANGUP_WAITING_OR_BG 5U
#define TX_IMS_RESP_REJECT_CALL 8U
#define TX_IMS_RESP_SEND_DTMF 9U
#define TX_IMS_RESP_START_DTMF 10U
#define TX_IMS_RESP_STOP_DTMF 11U
#define TX_IMS_RESP_SET_MUTE 12U
#define TX_IMS_RESP_GET_LAST_CALL_FAIL_CAUSE 14U
#define TX_IMS_RESP_RSP_MSG 15U
#define TX_IMS_RESP_GET_CURRENT_IMS_CALLS 16U

#define TX_IMS_IND_UNSOL_MSG 2U

#define HW_IMS_REQ_ACCEPT_CALL 590
#define HW_IMS_REQ_GET_LAST_CALL_FAIL_CAUSE 693
#define HW_IMS_UNSOL_CALL_STATE_CHANGED 2031
#define HW_IMS_UNSOL_CALL_RING_BACK_TONE 2033
#define HW_IMS_UNSOL_CS_REDIAL 2058
#define HW_IMS_UNSOL_SRVCC 2076

#define BRIDGE_ICCID_SERIAL_BASE 0x7FFF1000
#define BRIDGE_IMS_SERIAL_BASE 0x7FFF2000
#define MAX_IMS_PENDING 32

#define TX_IND_CELL_INFO_LIST_1_4 55U
#define TX_IND_DATA_CALL_LIST_CHANGED_1_4 58U
#define TX_IND_CURRENT_SIGNAL_STRENGTH_1_4 59U

#define RADIO_ERR_NONE 0
#define RADIO_ERR_REQUEST_NOT_SUPPORTED 6
#define RADIO_ERR_INVALID_ARGUMENTS 44

#define ALIGN4(x) (((x) + 3ULL) & ~3ULL)
#define ALIGN8(x) (((x) + 7ULL) & ~7ULL)

/* ---- Exact HIDL Wire Structs (verified against A17 framework.jar DEX) ---- */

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

struct RadioResponseInfo {
    int32_t type;
    int32_t serial;
    int32_t error;
};

struct V10_AppStatus {
    int32_t appType;
    int32_t appState;
    int32_t persoSubstate;
    uint32_t pad0;
    struct hidl_string_wire aidPtr;
    struct hidl_string_wire appLabelPtr;
    int32_t pin1Replaced;
    int32_t pin1;
    int32_t pin2;
    uint32_t pad1;
};

struct V10_CardStatus {
    int32_t cardState;
    int32_t universalPinState;
    int32_t gsmUmtsSubscriptionAppIndex;
    int32_t cdmaSubscriptionAppIndex;
    int32_t imsSubscriptionAppIndex;
    uint32_t pad0;
    struct hidl_vec_wire applications;
};

struct V14_CardStatus {
    struct V10_CardStatus base;
    int32_t physicalSlotId;
    uint32_t pad0;
    struct hidl_string_wire atr;
    struct hidl_string_wire iccid;
    struct hidl_string_wire eid;
};

struct V10_IccIo {
    int32_t command;
    int32_t fileId;
    struct hidl_string_wire path;
    int32_t p1;
    int32_t p2;
    int32_t p3;
    uint32_t pad0;
    struct hidl_string_wire data;
    struct hidl_string_wire pin2;
    struct hidl_string_wire aid;
};

struct V10_IccIoResult {
    int32_t sw1;
    int32_t sw2;
    struct hidl_string_wire simResponse;
};

struct V10_GsmSignalStrength {
    int32_t signalStrength;
    int32_t bitErrorRate;
    int32_t timingAdvance;
};

struct V10_CdmaSignalStrength {
    int32_t dbm;
    int32_t ecio;
};

struct V10_EvdoSignalStrength {
    int32_t dbm;
    int32_t ecio;
    int32_t signalNoiseRatio;
};

struct V10_LteSignalStrength {
    int32_t signalStrength;
    int32_t rsrp;
    int32_t rsrq;
    int32_t rssnr;
    int32_t cqi;
    int32_t timingAdvance;
};

struct V10_TdScdmaSignalStrength {
    int32_t rscp;
};

struct V12_TdscdmaSignalStrength {
    int32_t signalStrength;
    int32_t bitErrorRate;
    int32_t rscp;
};

struct V10_WcdmaSignalStrength {
    int32_t signalStrength;
    int32_t bitErrorRate;
};

struct V12_WcdmaSignalStrength {
    struct V10_WcdmaSignalStrength base;
    int32_t rscp;
    int32_t ecno;
};

struct V14_NrSignalStrength {
    int32_t ssRsrp;
    int32_t ssRsrq;
    int32_t ssSinr;
    int32_t csiRsrp;
    int32_t csiRsrq;
    int32_t csiSinr;
};

struct V10_SignalStrength {
    struct V10_GsmSignalStrength gw;
    struct V10_CdmaSignalStrength cdma;
    struct V10_EvdoSignalStrength evdo;
    struct V10_LteSignalStrength lte;
    struct V10_TdScdmaSignalStrength tdScdma;
};

struct V14_SignalStrength {
    struct V10_GsmSignalStrength gsm;
    struct V10_CdmaSignalStrength cdma;
    struct V10_EvdoSignalStrength evdo;
    struct V10_LteSignalStrength lte;
    struct V12_TdscdmaSignalStrength tdscdma;
    struct V12_WcdmaSignalStrength wcdma;
    struct V14_NrSignalStrength nr;
};

struct V10_SetupDataCallResult {
    int32_t status;
    int32_t suggestedRetryTime;
    int32_t cid;
    int32_t active;
    struct hidl_string_wire type;
    struct hidl_string_wire ifname;
    struct hidl_string_wire addresses;
    struct hidl_string_wire dnses;
    struct hidl_string_wire gateways;
    struct hidl_string_wire pcscf;
    int32_t mtu;
    uint32_t pad0;
};

struct V14_SetupDataCallResult {
    int32_t cause;
    int32_t suggestedRetryTime;
    int32_t cid;
    int32_t active;
    int32_t type;
    uint32_t pad0;
    struct hidl_string_wire ifname;
    struct hidl_vec_wire addresses;
    struct hidl_vec_wire dnses;
    struct hidl_vec_wire gateways;
    struct hidl_vec_wire pcscf;
    int32_t mtu;
    uint32_t pad1;
};

struct V10_DataProfileInfo {
    int32_t profileId;
    uint32_t pad0;
    struct hidl_string_wire apn;
    struct hidl_string_wire protocol;
    struct hidl_string_wire roamingProtocol;
    int32_t authType;
    uint32_t pad1;
    struct hidl_string_wire user;
    struct hidl_string_wire password;
    int32_t type;
    int32_t maxConnsTime;
    int32_t maxConns;
    int32_t waitTime;
    uint8_t enabled;
    uint8_t pad2[3];
    int32_t supportedApnTypesBitmap;
    int32_t bearerBitmap;
    int32_t mtu;
    int32_t mvnoType;
    uint32_t pad3;
    struct hidl_string_wire mvnoMatchData;
};

struct V14_DataProfileInfo {
    int32_t profileId;
    uint32_t pad0;
    struct hidl_string_wire apn;
    int32_t protocol;
    int32_t roamingProtocol;
    int32_t authType;
    uint32_t pad1;
    struct hidl_string_wire user;
    struct hidl_string_wire password;
    int32_t type;
    int32_t maxConnsTime;
    int32_t maxConns;
    int32_t waitTime;
    uint8_t enabled;
    uint8_t pad2[3];
    int32_t supportedApnTypesBitmap;
    int32_t bearerBitmap;
    int32_t mtu;
    uint8_t preferred;
    uint8_t persistent;
    uint8_t pad3[6];
};

struct V10_UusInfo {
    int32_t uusType;
    int32_t uusDcs;
    struct hidl_string_wire uusData;
};

struct V10_Call {
    int32_t state;
    int32_t index;
    int32_t toa;
    uint8_t isMpty;
    uint8_t isMT;
    int8_t als;
    uint8_t isVoice;
    uint8_t isVoicePrivacy;
    uint8_t pad0[7];
    struct hidl_string_wire number;
    int32_t numberPresentation;
    uint32_t pad1;
    struct hidl_string_wire name;
    int32_t namePresentation;
    uint32_t pad2;
    struct hidl_vec_wire uusInfo;
};

struct V12_Call {
    struct V10_Call base;
    int32_t audioQuality;
    uint32_t pad0;
};

struct V10_ImsSmsMessage {
    int32_t tech;
    uint8_t retry;
    uint8_t pad0[3];
    int32_t messageRef;
    uint32_t pad1;
    struct hidl_vec_wire cdmaMessage;
    struct hidl_vec_wire gsmMessage;
};
_Static_assert(sizeof(struct V10_ImsSmsMessage) == 48, "V10_ImsSmsMessage must be 48 bytes");

struct V10_LastCallFailCauseInfo {
    int32_t causeCode;
    uint32_t pad0;
    struct hidl_string_wire vendorCause;
};
_Static_assert(sizeof(struct V10_LastCallFailCauseInfo) == 24,
               "V10_LastCallFailCauseInfo must be 24 bytes");

struct Hw_RILImsCall {
    int32_t state;
    int32_t index;
    int32_t toa;
    uint8_t isMpty;
    uint8_t isMT;
    int8_t als;
    uint8_t isVoice;
    uint8_t isVoicePrivacy;
    uint8_t pad0[7];
    struct hidl_string_wire number;
    int32_t numberPresentation;
    uint32_t pad1;
    struct hidl_string_wire name;
    int32_t namePresentation;
    int32_t hwField0;
    int32_t hwField1;
    int32_t hwField2;
    int32_t hwField3;
    uint32_t pad2;
};
_Static_assert(sizeof(struct Hw_RILImsCall) == 88, "Hw_RILImsCall must be 88 bytes");

struct Hw_RspMsgPayload {
    int32_t causeOrCode;
    uint32_t pad0;
    struct hidl_vec_wire intData;
    struct hidl_string_wire strData;
    struct hidl_vec_wire strVec;
};
_Static_assert(sizeof(struct Hw_RspMsgPayload) == 56, "Hw_RspMsgPayload must be 56 bytes");

struct V10_CellIdentity {
    int32_t cellInfoType;
    uint32_t pad0;
    struct hidl_vec_wire cellIdentityGsm;
    struct hidl_vec_wire cellIdentityWcdma;
    struct hidl_vec_wire cellIdentityCdma;
    struct hidl_vec_wire cellIdentityLte;
    struct hidl_vec_wire cellIdentityTdscdma;
};

struct V12_CellIdentityOperatorNames {
    struct hidl_string_wire alphaLong;
    struct hidl_string_wire alphaShort;
};

struct V10_CellIdentityGsm {
    struct hidl_string_wire mcc;
    struct hidl_string_wire mnc;
    int32_t lac;
    int32_t cid;
    int32_t arfcn;
    int8_t bsic;
    uint8_t pad0[3];
};

struct V12_CellIdentityGsm {
    struct V10_CellIdentityGsm base;
    struct V12_CellIdentityOperatorNames operatorNames;
};

struct V10_CellIdentityWcdma {
    struct hidl_string_wire mcc;
    struct hidl_string_wire mnc;
    int32_t lac;
    int32_t cid;
    int32_t psc;
    int32_t uarfcn;
};

struct V12_CellIdentityWcdma {
    struct V10_CellIdentityWcdma base;
    struct V12_CellIdentityOperatorNames operatorNames;
};

struct V10_CellIdentityLte {
    struct hidl_string_wire mcc;
    struct hidl_string_wire mnc;
    int32_t ci;
    int32_t pci;
    int32_t tac;
    int32_t earfcn;
};

struct V12_CellIdentityLte {
    struct V10_CellIdentityLte base;
    struct V12_CellIdentityOperatorNames operatorNames;
    int32_t bandwidth;
    uint32_t pad0;
};

struct V10_CellIdentityCdma {
    int32_t networkId;
    int32_t systemId;
    int32_t baseStationId;
    int32_t longitude;
    int32_t latitude;
};

struct V12_CellIdentityCdma {
    struct V10_CellIdentityCdma base;
    uint32_t pad0;
    struct V12_CellIdentityOperatorNames operatorNames;
};

struct V10_CellIdentityTdscdma {
    struct hidl_string_wire mcc;
    struct hidl_string_wire mnc;
    int32_t lac;
    int32_t cid;
    int32_t cpid;
    uint32_t pad0;
};

struct V12_CellIdentityTdscdma {
    struct V10_CellIdentityTdscdma base;
    int32_t uarfcn;
    uint32_t pad0;
    struct V12_CellIdentityOperatorNames operatorNames;
};

struct V10_VoiceRegStateResult {
    int32_t regState;
    int32_t rat;
    uint8_t cssSupported;
    uint8_t pad0[3];
    int32_t roamingIndicator;
    int32_t systemIsInPrl;
    int32_t defaultRoamingIndicator;
    int32_t reasonForDenial;
    uint32_t pad1;
    struct V10_CellIdentity cellIdentity;
};

struct V10_DataRegStateResult {
    int32_t regState;
    int32_t rat;
    int32_t reasonDataDenied;
    int32_t maxDataCalls;
    struct V10_CellIdentity cellIdentity;
};

struct V14_LteVopsInfo {
    uint8_t isVopsSupported;
    uint8_t isEmcBearerSupported;
};

struct V14_DataRegStateVopsInfo {
    uint8_t hidl_d;
    struct V14_LteVopsInfo lteVopsInfo;
};

struct V14_NrIndicators {
    uint8_t isEndcAvailable;
    uint8_t isDcNrRestricted;
    uint8_t isNrAvailable;
};

struct V14_DataRegStateResult {
    struct V10_DataRegStateResult base;
    struct V14_DataRegStateVopsInfo vopsInfo;
    struct V14_NrIndicators nrIndicators;
    uint8_t pad0[2];
};

struct V10_CellInfoGsm {
    struct V10_CellIdentityGsm cellIdentityGsm;
    struct V10_GsmSignalStrength signalStrengthGsm;
    uint32_t pad0;
};

struct V12_CellInfoGsm {
    struct V12_CellIdentityGsm cellIdentityGsm;
    struct V10_GsmSignalStrength signalStrengthGsm;
    uint32_t pad0;
};

struct V10_CellInfoCdma {
    struct V10_CellIdentityCdma cellIdentityCdma;
    struct V10_CdmaSignalStrength signalStrengthCdma;
    struct V10_EvdoSignalStrength signalStrengthEvdo;
};

struct V12_CellInfoCdma {
    struct V12_CellIdentityCdma cellIdentityCdma;
    struct V10_CdmaSignalStrength signalStrengthCdma;
    struct V10_EvdoSignalStrength signalStrengthEvdo;
    uint32_t pad0;
};

struct V10_CellInfoLte {
    struct V10_CellIdentityLte cellIdentityLte;
    struct V10_LteSignalStrength signalStrengthLte;
};

struct V14_CellInfoLte {
    struct V12_CellIdentityLte cellIdentityLte;
    struct V10_LteSignalStrength signalStrengthLte;
    uint8_t isEndcAvailable;
    uint8_t pad0[7];
};

struct V10_CellInfoWcdma {
    struct V10_CellIdentityWcdma cellIdentityWcdma;
    struct V10_WcdmaSignalStrength signalStrengthWcdma;
};

struct V12_CellInfoWcdma {
    struct V12_CellIdentityWcdma cellIdentityWcdma;
    struct V12_WcdmaSignalStrength signalStrengthWcdma;
};

struct V10_CellInfoTdscdma {
    struct V10_CellIdentityTdscdma cellIdentityTdscdma;
    struct V10_TdScdmaSignalStrength signalStrengthTdscdma;
    uint32_t pad0;
};

struct V12_CellInfoTdscdma {
    struct V12_CellIdentityTdscdma cellIdentityTdscdma;
    struct V12_TdscdmaSignalStrength signalStrengthTdscdma;
    uint32_t pad0;
};

struct V10_CellInfo {
    int32_t cellInfoType;
    uint8_t registered;
    uint8_t pad0[3];
    int32_t timeStampType;
    uint32_t pad1;
    uint64_t timeStamp;
    struct hidl_vec_wire gsm;
    struct hidl_vec_wire cdma;
    struct hidl_vec_wire lte;
    struct hidl_vec_wire wcdma;
    struct hidl_vec_wire tdscdma;
};

struct V14_CellInfoUnion {
    uint8_t hidl_d;
    uint8_t pad0[7];
    union {
        struct V12_CellInfoGsm gsm;
        struct V12_CellInfoCdma cdma;
        struct V12_CellInfoWcdma wcdma;
        struct V12_CellInfoTdscdma tdscdma;
        struct V14_CellInfoLte lte;
        uint8_t max_pad[120];
    } u;
};

struct V14_CellInfo {
    uint8_t isRegistered;
    uint8_t pad0[3];
    int32_t connectionStatus;
    struct V14_CellInfoUnion info;
};

struct V14_CarrierRestrictionsWithPriority {
    struct hidl_vec_wire allowedCarriers;
    struct hidl_vec_wire excludedCarriers;
    uint8_t allowedCarriersPrioritized;
    uint8_t pad0[7];
};

struct V10_Dial {
    struct hidl_string_wire address;
    int32_t clir;
    uint32_t pad0;
    struct hidl_vec_wire uusInfo;
};

/* Compile-time ABI layout verification against A17 framework.jar DEX */
_Static_assert(sizeof(struct hidl_string_wire) == 16, "hidl_string size");
_Static_assert(sizeof(struct hidl_vec_wire) == 16, "hidl_vec size");
_Static_assert(sizeof(struct RadioResponseInfo) == 12, "RadioResponseInfo size");
_Static_assert(sizeof(struct V10_AppStatus) == 64, "V10_AppStatus size");
_Static_assert(sizeof(struct V10_CardStatus) == 40, "V10_CardStatus size");
_Static_assert(sizeof(struct V14_CardStatus) == 96, "V14_CardStatus size");
_Static_assert(offsetof(struct V14_CardStatus, physicalSlotId) == 40, "V14_CardStatus slot");
_Static_assert(offsetof(struct V14_CardStatus, atr) == 48, "V14_CardStatus atr");
_Static_assert(offsetof(struct V14_CardStatus, iccid) == 64, "V14_CardStatus iccid");
_Static_assert(offsetof(struct V14_CardStatus, eid) == 80, "V14_CardStatus eid");
_Static_assert(sizeof(struct V10_SignalStrength) == 60, "V10_SignalStrength size");
_Static_assert(sizeof(struct V14_SignalStrength) == 108, "V14_SignalStrength size");
_Static_assert(offsetof(struct V14_SignalStrength, tdscdma) == 56, "V14_SS tdscdma");
_Static_assert(offsetof(struct V14_SignalStrength, wcdma) == 68, "V14_SS wcdma");
_Static_assert(offsetof(struct V14_SignalStrength, nr) == 84, "V14_SS nr");
_Static_assert(sizeof(struct V10_SetupDataCallResult) == 120, "V10_SetupDataCallResult size");
_Static_assert(sizeof(struct V14_SetupDataCallResult) == 112, "V14_SetupDataCallResult size");
_Static_assert(offsetof(struct V14_SetupDataCallResult, ifname) == 24, "V14_SDC ifname");
_Static_assert(offsetof(struct V14_SetupDataCallResult, addresses) == 40, "V14_SDC addresses");
_Static_assert(offsetof(struct V14_SetupDataCallResult, mtu) == 104, "V14_SDC mtu");
_Static_assert(sizeof(struct V10_DataProfileInfo) == 152, "V10_DataProfileInfo size");
_Static_assert(sizeof(struct V14_DataProfileInfo) == 112, "V14_DataProfileInfo size");
_Static_assert(offsetof(struct V14_DataProfileInfo, preferred) == 104, "V14_DP preferred");
_Static_assert(offsetof(struct V14_DataProfileInfo, persistent) == 105, "V14_DP persistent");
_Static_assert(sizeof(struct V10_UusInfo) == 24, "V10_UusInfo size");
_Static_assert(sizeof(struct V10_Call) == 88, "V10_Call size");
_Static_assert(sizeof(struct V12_Call) == 96, "V12_Call size");
_Static_assert(sizeof(struct V10_CellIdentity) == 88, "V10_CellIdentity size");
_Static_assert(sizeof(struct V10_CellIdentityGsm) == 48, "V10_CellIdentityGsm size");
_Static_assert(sizeof(struct V12_CellIdentityGsm) == 80, "V12_CellIdentityGsm size");
_Static_assert(sizeof(struct V10_CellIdentityWcdma) == 48, "V10_CellIdentityWcdma size");
_Static_assert(sizeof(struct V12_CellIdentityWcdma) == 80, "V12_CellIdentityWcdma size");
_Static_assert(sizeof(struct V10_CellIdentityLte) == 48, "V10_CellIdentityLte size");
_Static_assert(sizeof(struct V12_CellIdentityLte) == 88, "V12_CellIdentityLte size");
_Static_assert(offsetof(struct V12_CellIdentityLte, operatorNames) == 48, "V12_CILte opNames");
_Static_assert(offsetof(struct V12_CellIdentityLte, bandwidth) == 80, "V12_CILte bw");
_Static_assert(sizeof(struct V10_CellIdentityCdma) == 20, "V10_CellIdentityCdma size");
_Static_assert(sizeof(struct V12_CellIdentityCdma) == 56, "V12_CellIdentityCdma size");
_Static_assert(sizeof(struct V10_CellIdentityTdscdma) == 48, "V10_CellIdentityTdscdma size");
_Static_assert(sizeof(struct V12_CellIdentityTdscdma) == 88, "V12_CellIdentityTdscdma size");
_Static_assert(offsetof(struct V12_CellIdentityTdscdma, uarfcn) == 48, "V12_CITds uarfcn");
_Static_assert(offsetof(struct V12_CellIdentityTdscdma, operatorNames) == 56, "V12_CITds opNames");
_Static_assert(sizeof(struct V10_VoiceRegStateResult) == 120, "V10_VoiceRegStateResult size");
_Static_assert(sizeof(struct V10_DataRegStateResult) == 104, "V10_DataRegStateResult size");
_Static_assert(sizeof(struct V14_DataRegStateVopsInfo) == 3, "V14_VopsInfo size");
_Static_assert(sizeof(struct V14_NrIndicators) == 3, "V14_NrIndicators size");
_Static_assert(sizeof(struct V14_DataRegStateResult) == 112, "V14_DataRegStateResult size");
_Static_assert(offsetof(struct V14_DataRegStateResult, vopsInfo) == 104, "V14_DRR vops");
_Static_assert(offsetof(struct V14_DataRegStateResult, nrIndicators) == 107, "V14_DRR nr");
_Static_assert(sizeof(struct V10_CellInfoGsm) == 64, "V10_CellInfoGsm size");
_Static_assert(sizeof(struct V12_CellInfoGsm) == 96, "V12_CellInfoGsm size");
_Static_assert(sizeof(struct V10_CellInfoCdma) == 40, "V10_CellInfoCdma size");
_Static_assert(sizeof(struct V12_CellInfoCdma) == 80, "V12_CellInfoCdma size");
_Static_assert(sizeof(struct V10_CellInfoLte) == 72, "V10_CellInfoLte size");
_Static_assert(sizeof(struct V14_CellInfoLte) == 120, "V14_CellInfoLte size");
_Static_assert(sizeof(struct V10_CellInfoWcdma) == 56, "V10_CellInfoWcdma size");
_Static_assert(sizeof(struct V12_CellInfoWcdma) == 96, "V12_CellInfoWcdma size");
_Static_assert(sizeof(struct V10_CellInfoTdscdma) == 56, "V10_CellInfoTdscdma size");
_Static_assert(sizeof(struct V12_CellInfoTdscdma) == 104, "V12_CellInfoTdscdma size");
_Static_assert(sizeof(struct V10_CellInfo) == 104, "V10_CellInfo size");
_Static_assert(sizeof(struct V14_CellInfoUnion) == 128, "V14_CellInfoUnion size");
_Static_assert(sizeof(struct V14_CellInfo) == 136, "V14_CellInfo size");
_Static_assert(sizeof(struct V14_CarrierRestrictionsWithPriority) == 40, "V14_CarrierRestr size");
_Static_assert(sizeof(struct V10_Dial) == 40, "V10_Dial size");
_Static_assert(sizeof(struct V10_IccIo) == 88, "V10_IccIo size");
_Static_assert(offsetof(struct V10_IccIo, path) == 8, "V10_IccIo.path");
_Static_assert(offsetof(struct V10_IccIo, p1) == 24, "V10_IccIo.p1");
_Static_assert(offsetof(struct V10_IccIo, data) == 40, "V10_IccIo.data");
_Static_assert(offsetof(struct V10_IccIo, pin2) == 56, "V10_IccIo.pin2");
_Static_assert(offsetof(struct V10_IccIo, aid) == 72, "V10_IccIo.aid");
_Static_assert(sizeof(struct V10_IccIoResult) == 24, "V10_IccIoResult size");
_Static_assert(offsetof(struct V10_IccIoResult, simResponse) == 8, "V10_IccIoResult.simResponse");

/* ---- Bridge Slot & Proxy State ---- */

#define PROXY_MAGIC 0x52494c34U
#define MAX_CARD_APPS 8
#define MAX_DEFERRED_CS 4

typedef struct {
    struct V10_AppStatus app;
    char aid[64];
    char label[64];
} SavedCardApp;

typedef struct {
    struct RadioResponseInfo info;
    struct V10_CardStatus cs;
    uint32_t app_cnt;
    SavedCardApp apps[MAX_CARD_APPS];
} DeferredCardStatus;

typedef enum {
    KIND_RADIO_SLOT = 1,
    KIND_RADIO_RESPONSE = 2,
    KIND_RADIO_INDICATION = 3,
    KIND_IMS_RESPONSE = 4,
    KIND_IMS_INDICATION = 5,
} ProxyKind;

typedef struct {
    bool valid;
    int32_t bridge_serial;
    int32_t fw_serial;
    uint32_t fw_resp_code;
} ImsPendingReq;

struct RadioSlot;

typedef struct ProxyObj {
    uint32_t magic;
    ProxyKind kind;
    int slot_idx;
    struct RadioSlot *slot;
    int32_t strong_refs;
    int32_t weak_refs;
    int32_t in_flight;
    bool kernel_acquired;
    struct ProxyObj *next;
} ProxyObj;

#define MAX_SLOTS 2
#define EMERG_SERIAL_RING 16

typedef struct RadioSlot {
    int slot_idx;
    const char *inst_name;
    uint32_t vendor_radio_handle;
    uint32_t vendor_ims_handle;

    bionic_mutex_t lock;
    uint32_t fw_resp_handle;
    uint32_t fw_ind_handle;
    bool modem_enabled;
    int32_t emerg_serials[EMERG_SERIAL_RING];
    uint8_t emerg_valid[EMERG_SERIAL_RING];
    size_t emerg_head;

    bool has_ims_calls;
    bool last_call_was_ims;
    uint32_t ims_call_mask;
    uint32_t ims_next_serial;
    ImsPendingReq ims_pending[MAX_IMS_PENDING];

    char cached_iccid[32];
    bool iccid_query_inflight;
    int32_t iccid_query_serial;
    uint32_t iccid_query_gen;
    int32_t snoop_iccid_serial;
    bool snoop_iccid_valid;
    DeferredCardStatus deferred_cs[MAX_DEFERRED_CS];
    uint32_t deferred_cs_cnt;

    ProxyObj *radio_proxy;
    ProxyObj *resp_proxy;
    ProxyObj *ind_proxy;
    ProxyObj *ims_resp_proxy;
    ProxyObj *ims_ind_proxy;
} RadioSlot;

static int g_binder_fd = -1;
static void *g_mmap_base = MAP_FAILED;
static bionic_mutex_t g_proxy_lock;
static ProxyObj *g_proxies = NULL;
static _Atomic int32_t g_worker_count = 0;
static RadioSlot g_slots[MAX_SLOTS];
static const uint8_t g_empty_buf[8] = {0};

static void binder_write_cmd(const void *cmd_buf, size_t cmd_len);
static int binder_transact_sg(uint32_t handle, uint32_t code, uint32_t flags,
                              const void *data, size_t data_size,
                              const binder_size_t *offsets, size_t offsets_size,
                              binder_size_t buffers_size,
                              struct binder_transaction_data *reply_out,
                              bool *got_reply_out);
static void looper_dispatch(const void *rbuf, size_t rlen);
static bool step_one_br_cmd(const uint8_t **cur_io, const uint8_t *end);

/* ---- Binder Low-level I/O & Handle Reference Counting ---- */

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

/* ---- Proxy Registry ---- */

static ProxyObj *proxy_create(ProxyKind kind, int slot_idx, RadioSlot *slot) {
    ProxyObj *p = (ProxyObj *)calloc(1, sizeof(ProxyObj));
    if (!p) return NULL;
    p->magic = PROXY_MAGIC;
    p->kind = kind;
    p->slot_idx = slot_idx;
    p->slot = slot;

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
    pthread_mutex_lock(&g_proxy_lock);
    if (proxy_is_valid_locked(p) && p->in_flight > 0) {
        p->in_flight--;
    }
    pthread_mutex_unlock(&g_proxy_lock);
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

    pthread_mutex_lock(&g_proxy_lock);
    if (proxy_is_valid_locked(p)) {
        if (cmd == BR_RELEASE) {
            p->strong_refs--;
        } else {
            p->weak_refs--;
        }
    }
    pthread_mutex_unlock(&g_proxy_lock);
}

/* ---- Dynamic Scatter-Gather HidlParcelBuilder & HidlParcelReader ---- */

typedef struct {
    uint8_t *data;
    size_t data_size;
    size_t data_cap;
    binder_size_t *offsets;
    size_t num_offsets;
    size_t offsets_cap;
    void **allocs;
    size_t num_allocs;
    size_t allocs_cap;
    bool oom;
} HidlParcelBuilder;

static void pb_init(HidlParcelBuilder *pb) {
    memset(pb, 0, sizeof(*pb));
}

static void pb_free(HidlParcelBuilder *pb) {
    for (size_t i = 0; i < pb->num_allocs; i++) {
        free(pb->allocs[i]);
    }
    free(pb->allocs);
    free(pb->data);
    free(pb->offsets);
    memset(pb, 0, sizeof(*pb));
}

static void *pb_alloc(HidlParcelBuilder *pb, size_t size) {
    if (pb->oom) return NULL;
    size_t alloc_sz = size > 0 ? size : 1;
    void *ptr = calloc(1, alloc_sz);
    if (!ptr) {
        pb->oom = true;
        return NULL;
    }
    if (pb->num_allocs == pb->allocs_cap) {
        size_t ncap = pb->allocs_cap ? pb->allocs_cap * 2 : 32;
        void **narr = (void **)realloc(pb->allocs, ncap * sizeof(void *));
        if (!narr) {
            free(ptr);
            pb->oom = true;
            return NULL;
        }
        pb->allocs = narr;
        pb->allocs_cap = ncap;
    }
    pb->allocs[pb->num_allocs++] = ptr;
    return ptr;
}

static bool pb_reserve_data(HidlParcelBuilder *pb, size_t extra) {
    if (pb->oom) return false;
    if (pb->data_size + extra <= pb->data_cap) return true;
    size_t ncap = pb->data_cap ? pb->data_cap * 2 : 512;
    while (ncap < pb->data_size + extra) ncap *= 2;
    uint8_t *nd = (uint8_t *)realloc(pb->data, ncap);
    if (!nd) {
        pb->oom = true;
        return false;
    }
    pb->data = nd;
    pb->data_cap = ncap;
    return true;
}

static bool pb_push_offset(HidlParcelBuilder *pb, binder_size_t off) {
    if (pb->oom) return false;
    if (pb->num_offsets == pb->offsets_cap) {
        size_t ncap = pb->offsets_cap ? pb->offsets_cap * 2 : 16;
        binder_size_t *no = (binder_size_t *)realloc(pb->offsets, ncap * sizeof(binder_size_t));
        if (!no) {
            pb->oom = true;
            return false;
        }
        pb->offsets = no;
        pb->offsets_cap = ncap;
    }
    pb->offsets[pb->num_offsets++] = off;
    return true;
}

static void pb_write_bytes(HidlParcelBuilder *pb, const void *src, size_t len) {
    if (!pb_reserve_data(pb, len)) return;
    memcpy(pb->data + pb->data_size, src, len);
    pb->data_size += len;
}

static void pb_write_iface_token(HidlParcelBuilder *pb, const char *tok) {
    size_t raw_len = strlen(tok) + 1;
    size_t padded = ALIGN4(raw_len);
    if (!pb_reserve_data(pb, padded)) return;
    memset(pb->data + pb->data_size, 0, padded);
    memcpy(pb->data + pb->data_size, tok, raw_len);
    pb->data_size += padded;
}

static void pb_write_i32(HidlParcelBuilder *pb, int32_t v) {
    pb_write_bytes(pb, &v, sizeof(v));
}

static void pb_write_bool(HidlParcelBuilder *pb, bool v) {
    uint32_t w = v ? 1U : 0U;
    pb_write_bytes(pb, &w, sizeof(w));
}

static ssize_t pb_add_buf_obj(HidlParcelBuilder *pb, uint32_t flags, const void *buf, size_t len,
                              size_t parent_idx, size_t parent_offset) {
    if (pb->oom) return -1;
    binder_size_t off = (binder_size_t)pb->data_size;
    struct binder_buffer_object bbo;
    memset(&bbo, 0, sizeof(bbo));
    bbo.hdr.type = BINDER_TYPE_PTR;
    bbo.flags = flags;
    bbo.buffer = (binder_uintptr_t)(len > 0 ? buf : g_empty_buf);
    bbo.length = (binder_size_t)len;
    bbo.parent = (binder_size_t)parent_idx;
    bbo.parent_offset = (binder_size_t)parent_offset;
    pb_write_bytes(pb, &bbo, sizeof(bbo));
    if (!pb_push_offset(pb, off)) return -1;
    return (ssize_t)(pb->num_offsets - 1);
}

static ssize_t pb_add_root_buf(HidlParcelBuilder *pb, const void *buf, size_t len) {
    return pb_add_buf_obj(pb, 0U, buf, len, 0U, 0U);
}

static ssize_t pb_add_child_buf(HidlParcelBuilder *pb, ssize_t parent_idx,
                                size_t parent_offset, const void *buf, size_t len) {
    if (parent_idx < 0 || pb->oom) return -1;
    return pb_add_buf_obj(pb, BINDER_BUFFER_FLAG_HAS_PARENT, buf, len,
                          (size_t)parent_idx, parent_offset);
}

/* Writes a hidl_string_wire at field_off inside parent_buf AND emits its NUL child PTR. */
static void pb_emit_string(HidlParcelBuilder *pb, ssize_t parent_idx, void *parent_buf,
                           size_t field_off, const char *str) {
    if (parent_idx < 0 || pb->oom) return;
    if (!str) str = "";
    size_t slen = strlen(str);
    char *copy = (char *)pb_alloc(pb, slen + 1);
    if (!copy) return;
    if (slen > 0) memcpy(copy, str, slen);
    copy[slen] = '\0';

    struct hidl_string_wire sw = {0, (uint32_t)slen, 0};
    memcpy((uint8_t *)parent_buf + field_off, &sw, sizeof(sw));
    pb_add_child_buf(pb, parent_idx, field_off, copy, slen + 1);
}

/* Emits a hidl_vec<T> header at field_off inside parent_buf AND child array PTR (or len=0). */
static ssize_t pb_emit_vec_field(HidlParcelBuilder *pb, ssize_t parent_idx, void *parent_buf,
                                 size_t field_off, uint32_t count, size_t elem_size,
                                 void **elems_buf_out) {
    struct hidl_vec_wire vw = {0, count, 0};
    memcpy((uint8_t *)parent_buf + field_off, &vw, sizeof(vw));
    if (count == 0) {
        if (elems_buf_out) *elems_buf_out = NULL;
        return pb_add_child_buf(pb, parent_idx, field_off, g_empty_buf, 0);
    }
    void *ebuf = pb_alloc(pb, (size_t)count * elem_size);
    if (!ebuf) {
        if (elems_buf_out) *elems_buf_out = NULL;
        return -1;
    }
    if (elems_buf_out) *elems_buf_out = ebuf;
    return pb_add_child_buf(pb, parent_idx, field_off, ebuf, (size_t)count * elem_size);
}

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

/* Parcel Reader for incoming BR_TRANSACTION */
typedef struct {
    const uint8_t *data;
    size_t data_size;
    const binder_size_t *offsets;
    size_t num_offsets;
    size_t cursor;
} HidlParcelReader;

static void pr_init(HidlParcelReader *pr, const struct binder_transaction_data *tr) {
    pr->data = (const uint8_t *)(uintptr_t)tr->data.ptr.buffer;
    pr->data_size = tr->data_size;
    pr->offsets = (const binder_size_t *)(uintptr_t)tr->data.ptr.offsets;
    pr->num_offsets = tr->offsets_size / sizeof(binder_size_t);
    pr->cursor = 0;
}

static bool pr_skip_iface_token(HidlParcelReader *pr) {
    if (!pr->data || pr->cursor >= pr->data_size) return false;
    size_t pos = pr->cursor;
    while (pos < pr->data_size && pr->data[pos] != '\0') pos++;
    if (pos >= pr->data_size) return false;
    pr->cursor = ALIGN4(pos + 1);
    return pr->cursor <= pr->data_size;
}

static bool pr_read_i32(HidlParcelReader *pr, int32_t *out) {
    if (pr->cursor + 4 > pr->data_size) return false;
    memcpy(out, pr->data + pr->cursor, 4);
    pr->cursor += 4;
    return true;
}

static bool pr_read_bool(HidlParcelReader *pr, bool *out) {
    int32_t w = 0;
    if (!pr_read_i32(pr, &w)) return false;
    *out = ((w & 0xff) != 0);
    return true;
}

static const struct binder_buffer_object *pr_get_bbo(const HidlParcelReader *pr, size_t idx) {
    if (idx >= pr->num_offsets) return NULL;
    binder_size_t off = pr->offsets[idx];
    if (off + sizeof(struct binder_buffer_object) > pr->data_size) return NULL;
    const struct binder_buffer_object *bbo =
        (const struct binder_buffer_object *)(pr->data + off);
    if (bbo->hdr.type != BINDER_TYPE_PTR) return NULL;
    return bbo;
}

static const struct binder_buffer_object *pr_read_root_buf(HidlParcelReader *pr,
                                                           size_t min_len,
                                                           size_t *obj_idx_out) {
    for (size_t i = 0; i < pr->num_offsets; i++) {
        if (pr->offsets[i] == pr->cursor) {
            const struct binder_buffer_object *bbo = pr_get_bbo(pr, i);
            if (!bbo || (bbo->flags & BINDER_BUFFER_FLAG_HAS_PARENT) != 0) return NULL;
            if (bbo->length < min_len) return NULL;
            pr->cursor += sizeof(struct binder_buffer_object);
            for (size_t j = i + 1; j < pr->num_offsets && pr->offsets[j] == pr->cursor; j++) {
                const struct binder_buffer_object *cb = pr_get_bbo(pr, j);
                if (!cb || (cb->flags & BINDER_BUFFER_FLAG_HAS_PARENT) == 0) break;
                pr->cursor += sizeof(struct binder_buffer_object);
            }
            if (obj_idx_out) *obj_idx_out = i;
            return bbo;
        }
    }
    return NULL;
}

static const struct binder_buffer_object *pr_find_child(const HidlParcelReader *pr,
                                                        size_t parent_idx,
                                                        size_t parent_offset) {
    if (parent_idx == (size_t)-1) return NULL;
    for (size_t i = parent_idx + 1; i < pr->num_offsets; i++) {
        const struct binder_buffer_object *bbo = pr_get_bbo(pr, i);
        if (!bbo) continue;
        if ((bbo->flags & BINDER_BUFFER_FLAG_HAS_PARENT) != 0 &&
            bbo->parent == parent_idx &&
            bbo->parent_offset == parent_offset) {
            return bbo;
        }
    }
    return NULL;
}

static const char *pr_read_child_str(const HidlParcelReader *pr, size_t parent_idx,
                                     size_t field_off, size_t base_off) {
    const struct binder_buffer_object *bbo = pr_find_child(pr, parent_idx, base_off + field_off);
    if (!bbo || bbo->length == 0 || !bbo->buffer) return "";
    const char *s = (const char *)(uintptr_t)bbo->buffer;
    if (s[bbo->length - 1] != '\0') return "";
    return s;
}

static const uint8_t *pr_read_child_vec(const HidlParcelReader *pr, size_t parent_idx,
                                        const uint8_t *parent_buf, size_t field_off,
                                        size_t base_off, size_t elem_size,
                                        uint32_t *count_out, size_t *vec_obj_idx_out) {
    *count_out = 0;
    *vec_obj_idx_out = (size_t)-1;
    struct hidl_vec_wire vw;
    memcpy(&vw, parent_buf + base_off + field_off, sizeof(vw));
    if (vw.size == 0) return NULL;

    for (size_t i = parent_idx + 1; i < pr->num_offsets; i++) {
        const struct binder_buffer_object *bbo = pr_get_bbo(pr, i);
        if (!bbo) continue;
        if ((bbo->flags & BINDER_BUFFER_FLAG_HAS_PARENT) != 0 &&
            bbo->parent == parent_idx &&
            bbo->parent_offset == base_off + field_off) {
            if (bbo->length < (size_t)vw.size * elem_size || !bbo->buffer) return NULL;
            *count_out = vw.size;
            *vec_obj_idx_out = i;
            return (const uint8_t *)(uintptr_t)bbo->buffer;
        }
    }
    return NULL;
}

/* ---- Reply / Transaction Transport ---- */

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
                if (flags & TF_ONE_WAY) {
                    if (cur < end) looper_dispatch(cur, (size_t)(end - cur));
                    return 0;
                }
            } else if (cmd == BR_REPLY) {
                cur += sizeof(cmd);
                if ((size_t)(end - cur) >= sizeof(*reply_out)) {
                    memcpy(reply_out, cur, sizeof(*reply_out));
                    *got_reply_out = true;
                    cur += sizeof(*reply_out);
                }
                if (cur < end) looper_dispatch(cur, (size_t)(end - cur));
                return 0;
            } else if (cmd == BR_DEAD_REPLY) {
                cur += sizeof(cmd);
                ALOGE("binder_transact_sg: BR_DEAD_REPLY handle=%u code=%u", handle, code);
                if (cur < end) looper_dispatch(cur, (size_t)(end - cur));
                return -2;
            } else if (cmd == BR_FAILED_REPLY) {
                cur += sizeof(cmd);
                ALOGE("binder_transact_sg: BR_FAILED_REPLY handle=%u code=%u", handle, code);
                if (cur < end) looper_dispatch(cur, (size_t)(end - cur));
                return -3;
            } else {
                if (!step_one_br_cmd(&cur, end)) break;
            }
        }
    }
}

static int send_pb_oneway(uint32_t handle, uint32_t code, HidlParcelBuilder *pb) {
    if (pb->oom) {
        ALOGE("OOM building parcel for handle=%u code=%u", handle, code);
        return -1;
    }
    size_t offs_bytes = pb->num_offsets * sizeof(binder_size_t);
    binder_size_t sg_sz = compute_sg_buffers_size(pb->data, pb->offsets, pb->num_offsets);
    bool dummy_got = false;
    return binder_transact_sg(handle, code, TF_ONE_WAY, pb->data, pb->data_size,
                              pb->offsets, offs_bytes, sg_sz, NULL, &dummy_got);
}

static int send_pb_to_vendor(RadioSlot *slot, uint32_t code, HidlParcelBuilder *pb) {
    int rc = send_pb_oneway(slot->vendor_radio_handle, code, pb);
    if (rc == -2) {
        ALOGE("Vendor rild died (BR_DEAD_REPLY slot%d code=%u); exiting for init restart",
              slot->slot_idx + 1, code);
        exit(1);
    }
    return rc;
}

static void collect_and_close_fds(const uint8_t *data, size_t data_size,
                                  const binder_size_t *offsets, size_t num_offsets) {
    for (size_t i = 0; i < num_offsets; i++) {
        if (offsets[i] + sizeof(struct binder_object_header) > data_size) continue;
        const struct binder_object_header *hdr =
            (const struct binder_object_header *)(data + offsets[i]);
        if (hdr->type == BINDER_TYPE_FD) {
            const struct binder_fd_object *fdo = (const struct binder_fd_object *)hdr;
            close((int)fdo->fd);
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
                    for (binder_size_t j = 0; j < fda->num_fds; j++) close(arr[j]);
                }
            }
        }
    }
}

/* ---- Interface Chain / Base HAL Metadata ---- */

static size_t get_chain_strings(ProxyKind kind, const char *out[4]) {
    switch (kind) {
        case KIND_RADIO_SLOT:
            /* Omit @1.1 and @1.0 so hwservicemanager preserves vendor rild's @1.1 entries */
            out[0] = "android.hardware.radio@1.4::IRadio";
            out[1] = "android.hardware.radio@1.3::IRadio";
            out[2] = "android.hardware.radio@1.2::IRadio";
            out[3] = "android.hidl.base@1.0::IBase";
            return 4;
        case KIND_RADIO_RESPONSE:
            out[0] = "android.hardware.radio@1.1::IRadioResponse";
            out[1] = "android.hardware.radio@1.0::IRadioResponse";
            out[2] = "android.hidl.base@1.0::IBase";
            return 3;
        case KIND_RADIO_INDICATION:
            out[0] = "android.hardware.radio@1.1::IRadioIndication";
            out[1] = "android.hardware.radio@1.0::IRadioIndication";
            out[2] = "android.hidl.base@1.0::IBase";
            return 3;
        case KIND_IMS_RESPONSE:
            out[0] = TOK_HW_RADIO_IMS_RESP_1_0;
            out[1] = "android.hidl.base@1.0::IBase";
            return 2;
        case KIND_IMS_INDICATION:
            out[0] = TOK_HW_RADIO_IMS_IND_1_0;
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
    }
}

/* ---- Telephony Conversion Helpers ---- */

static int32_t access_network_to_radio_tech(int32_t an) {
    switch (an) {
        case 1: return 16; /* GERAN -> GSM */
        case 2: return 3;  /* UTRAN -> UMTS */
        case 3: return 14; /* EUTRAN -> LTE */
        case 4: return 4;  /* CDMA2000 -> IS95A */
        case 5: return 18; /* IWLAN -> IWLAN */
        default: return 0; /* UNKNOWN */
    }
}

static const char *pdp_type_to_str(int32_t pdp) {
    switch (pdp) {
        case 0: return "IP";
        case 1: return "IPV6";
        case 2: return "IPV4V6";
        case 3: return "PPP";
        case 4: return "NON-IP";
        case 5: return "UNSTRUCTURED";
        default: return "";
    }
}

static int32_t pdp_str_to_type(const char *s) {
    if (!s || !s[0]) return -1;
    if (strcmp(s, "IP") == 0) return 0;
    if (strcmp(s, "IPV6") == 0) return 1;
    if (strcmp(s, "IPV4V6") == 0) return 2;
    if (strcmp(s, "PPP") == 0) return 3;
    if (strcmp(s, "NON-IP") == 0) return 4;
    if (strcmp(s, "UNSTRUCTURED") == 0) return 5;
    return -1;
}

static int32_t nt_to_raf_bitmap(int32_t nt) {
    static const int32_t kTable[23] = {
        0x18e0e, /* 0: GSM_WCDMA */
        0x10006, /* 1: GSM_ONLY */
        0x08e08, /* 2: WCDMA */
        0x18e0e, /* 3: GSM_WCDMA_AUTO */
        0x031f0, /* 4: CDMA_EVDO_AUTO */
        0x00070, /* 5: CDMA_ONLY */
        0x03180, /* 6: EVDO_ONLY */
        0x1bffe, /* 7: GSM_WCDMA_CDMA_EVDO_AUTO */
        0x871f0, /* 8: LTE_CDMA_EVDO */
        0x9ce0e, /* 9: LTE_GSM_WCDMA */
        0x9fffe, /* 10: LTE_CMDA_EVDO_GSM_WCDMA */
        0x84000, /* 11: LTE_ONLY */
        0x8ce08, /* 12: LTE_WCDMA */
        0x20000, /* 13: TD_SCDMA_ONLY */
        0x28e08, /* 14: TD_SCDMA_WCDMA */
        0xa4000, /* 15: TD_SCDMA_LTE */
        0x30006, /* 16: TD_SCDMA_GSM */
        0xb4006, /* 17: TD_SCDMA_GSM_LTE */
        0x38e0e, /* 18: TD_SCDMA_GSM_WCDMA */
        0xace08, /* 19: TD_SCDMA_WCDMA_LTE */
        0xbce0e, /* 20: TD_SCDMA_GSM_WCDMA_LTE */
        0x3bffe, /* 21: TD_SCDMA_GSM_WCDMA_CDMA_EVDO_AUTO */
        0xbfffe, /* 22: TD_SCDMA_LTE_CDMA_EVDO_GSM_WCDMA */
    };
    if (nt >= 0 && nt < 23) return kTable[nt];
    return 0x9ce0e;
}

static int32_t raf_bitmap_to_nt(int32_t raf) {
    int32_t masked = raf & ~(1 << 20); /* Strip NR */
    bool gsm = (masked & 0x10006) != 0;
    bool wcdma = (masked & 0x08e08) != 0;
    bool cdma = (masked & 0x00070) != 0;
    bool evdo = (masked & 0x03180) != 0;
    bool lte = (masked & 0x84000) != 0;
    bool tds = (masked & 0x20000) != 0;

    if (tds) {
        if (lte && cdma && evdo && gsm && wcdma) return 22;
        if (gsm && wcdma && cdma && evdo) return 21;
        if (gsm && wcdma && lte) return 20;
        if (wcdma && lte) return 19;
        if (gsm && wcdma) return 18;
        if (gsm && lte) return 17;
        if (gsm) return 16;
        if (lte) return 15;
        if (wcdma) return 14;
        return 13;
    }
    if (lte) {
        if (cdma && evdo && gsm && wcdma) return 10;
        if (cdma && evdo) return 8;
        if (gsm && wcdma) return 9;
        if (wcdma) return 12;
        return 11;
    }
    if (gsm && wcdma && cdma && evdo) return 7;
    if (cdma && evdo) return 4;
    if (evdo) return 6;
    if (cdma) return 5;
    if (gsm && wcdma) return 0;
    if (wcdma) return 2;
    if (gsm) return 1;
    return 9;
}

static void record_emerg_serial(RadioSlot *slot, int32_t serial) {
    pthread_mutex_lock(&slot->lock);
    slot->emerg_serials[slot->emerg_head] = serial;
    slot->emerg_valid[slot->emerg_head] = 1;
    slot->emerg_head = (slot->emerg_head + 1) % EMERG_SERIAL_RING;
    pthread_mutex_unlock(&slot->lock);
}

static bool consume_emerg_serial(RadioSlot *slot, int32_t serial) {
    bool hit = false;
    pthread_mutex_lock(&slot->lock);
    for (size_t i = 0; i < EMERG_SERIAL_RING; i++) {
        if (slot->emerg_valid[i] && slot->emerg_serials[i] == serial) {
            slot->emerg_valid[i] = 0;
            hit = true;
            break;
        }
    }
    pthread_mutex_unlock(&slot->lock);
    return hit;
}

static uint32_t get_fw_resp_handle(RadioSlot *slot) {
    pthread_mutex_lock(&slot->lock);
    uint32_t h = slot->fw_resp_handle;
    pthread_mutex_unlock(&slot->lock);
    return h;
}

static uint32_t get_fw_ind_handle(RadioSlot *slot) {
    pthread_mutex_lock(&slot->lock);
    uint32_t h = slot->fw_ind_handle;
    pthread_mutex_unlock(&slot->lock);
    return h;
}

static void send_simple_resp_error(RadioSlot *slot, const char *tok, uint32_t resp_code,
                                   int32_t serial, int32_t err) {
    uint32_t fw_resp = get_fw_resp_handle(slot);
    if (fw_resp == 0) return;
    HidlParcelBuilder pb;
    pb_init(&pb);
    pb_write_iface_token(&pb, tok);
    struct RadioResponseInfo *info = (struct RadioResponseInfo *)pb_alloc(&pb, sizeof(*info));
    if (info) {
        info->type = 0;
        info->serial = serial;
        info->error = err;
        pb_add_root_buf(&pb, info, sizeof(*info));
    }
    send_pb_oneway(fw_resp, resp_code, &pb);
    pb_free(&pb);
}

/* ---- EF_ICCID Cache, Decoder & Async Deferred CardStatus Helpers ---- */

static void safe_copy_str(char *dst, size_t cap, const char *src) {
    if (!dst || cap == 0) return;
    if (!src) {
        dst[0] = '\0';
        return;
    }
    size_t i = 0;
    while (i + 1 < cap && src[i] != '\0') {
        dst[i] = src[i];
        i++;
    }
    dst[i] = '\0';
}

static int hex_upper_char(char c) {
    if (c >= '0' && c <= '9') return c;
    if (c >= 'A' && c <= 'F') return c;
    if (c >= 'a' && c <= 'f') return c - 'a' + 'A';
    return -1;
}

static bool decode_iccid_bcd(const char *hex, char *out, size_t out_cap) {
    if (!hex || !out || out_cap < 2) return false;
    size_t len = strlen(hex);
    if (len < 2 || (len & 1U) != 0) return false;
    if (len >= out_cap) return false;

    size_t pos = 0;
    for (size_t i = 0; i < len; i += 2) {
        int hi = hex_upper_char(hex[i + 1]);
        int lo = hex_upper_char(hex[i]);
        if (hi < 0 || lo < 0) return false;
        out[pos++] = (char)hi;
        out[pos++] = (char)lo;
    }
    while (pos > 0 && out[pos - 1] == 'F') {
        pos--;
    }
    out[pos] = '\0';
    return (pos >= 10 && pos <= 24);
}

static void emit_card_status_1_4(RadioSlot *slot, const DeferredCardStatus *dcs,
                                 const char *iccid) {
    uint32_t fw_resp = get_fw_resp_handle(slot);
    if (fw_resp == 0) return;

    HidlParcelBuilder pb;
    pb_init(&pb);
    pb_write_iface_token(&pb, TOK_RADIO_RESP_1_4);
    struct RadioResponseInfo *oi = (struct RadioResponseInfo *)pb_alloc(&pb, sizeof(*oi));
    if (oi) {
        *oi = dcs->info;
        pb_add_root_buf(&pb, oi, sizeof(*oi));
    }

    struct V14_CardStatus *out_cs =
        (struct V14_CardStatus *)pb_alloc(&pb, sizeof(*out_cs));
    ssize_t out_cs_idx = pb_add_root_buf(&pb, out_cs, sizeof(*out_cs));
    if (out_cs && out_cs_idx >= 0) {
        out_cs->base = dcs->cs;
        out_cs->physicalSlotId = slot->slot_idx;
        out_cs->pad0 = 0;

        void *out_apps = NULL;
        ssize_t out_apps_idx = pb_emit_vec_field(&pb, out_cs_idx, out_cs,
                                                 offsetof(struct V14_CardStatus, base.applications),
                                                 dcs->app_cnt, sizeof(struct V10_AppStatus),
                                                 &out_apps);
        for (uint32_t i = 0; out_apps && i < dcs->app_cnt; i++) {
            size_t aoff = i * sizeof(struct V10_AppStatus);
            struct V10_AppStatus *da = (struct V10_AppStatus *)((uint8_t *)out_apps + aoff);
            *da = dcs->apps[i].app;
            pb_emit_string(&pb, out_apps_idx, out_apps,
                           aoff + offsetof(struct V10_AppStatus, aidPtr),
                           dcs->apps[i].aid);
            pb_emit_string(&pb, out_apps_idx, out_apps,
                           aoff + offsetof(struct V10_AppStatus, appLabelPtr),
                           dcs->apps[i].label);
        }
        pb_emit_string(&pb, out_cs_idx, out_cs, offsetof(struct V14_CardStatus, atr), "");
        pb_emit_string(&pb, out_cs_idx, out_cs, offsetof(struct V14_CardStatus, iccid),
                       iccid ? iccid : "");
        pb_emit_string(&pb, out_cs_idx, out_cs, offsetof(struct V14_CardStatus, eid), "");
    }

    send_pb_oneway(fw_resp, TX_RESP_GET_ICC_CARD_STATUS_1_4, &pb);
    pb_free(&pb);
}

static void flush_deferred_card_statuses(RadioSlot *slot) {
    DeferredCardStatus local_dcs[MAX_DEFERRED_CS];
    uint32_t cnt = 0;
    char local_iccid[32];

    pthread_mutex_lock(&slot->lock);
    cnt = slot->deferred_cs_cnt;
    if (cnt > MAX_DEFERRED_CS) cnt = MAX_DEFERRED_CS;
    for (uint32_t i = 0; i < cnt; i++) {
        local_dcs[i] = slot->deferred_cs[i];
    }
    safe_copy_str(local_iccid, sizeof(local_iccid), slot->cached_iccid);
    slot->deferred_cs_cnt = 0;
    slot->iccid_query_inflight = false;
    pthread_mutex_unlock(&slot->lock);

    for (uint32_t i = 0; i < cnt; i++) {
        emit_card_status_1_4(slot, &local_dcs[i], local_iccid);
    }
}

typedef struct {
    RadioSlot *slot;
    uint32_t gen;
} IccidTimeoutArg;

static void *iccid_timeout_thread(void *arg) {
    IccidTimeoutArg *ta = (IccidTimeoutArg *)arg;
    RadioSlot *slot = ta->slot;
    uint32_t gen = ta->gen;
    free(ta);

    usleep(1500000);

    pthread_mutex_lock(&slot->lock);
    bool timed_out = (slot->iccid_query_inflight && slot->iccid_query_gen == gen);
    pthread_mutex_unlock(&slot->lock);

    if (timed_out) {
        ALOGW("slot%d EF_ICCID query timed out (gen=%u); flushing CardStatus with empty iccid",
              slot->slot_idx + 1, gen);
        flush_deferred_card_statuses(slot);
    }
    return NULL;
}

static void send_internal_read_iccid(RadioSlot *slot, int32_t serial, const char *aid) {
    HidlParcelBuilder pb;
    pb_init(&pb);
    pb_write_iface_token(&pb, TOK_RADIO_1_0);
    pb_write_i32(&pb, serial);

    struct V10_IccIo *io = (struct V10_IccIo *)pb_alloc(&pb, sizeof(*io));
    ssize_t io_idx = pb_add_root_buf(&pb, io, sizeof(*io));
    if (io && io_idx >= 0) {
        io->command = 0xB0;
        io->fileId = 0x2FE2;
        io->p1 = 0;
        io->p2 = 0;
        io->p3 = 10;
        pb_emit_string(&pb, io_idx, io, offsetof(struct V10_IccIo, path), "3F00");
        pb_emit_string(&pb, io_idx, io, offsetof(struct V10_IccIo, data), "");
        pb_emit_string(&pb, io_idx, io, offsetof(struct V10_IccIo, pin2), "");
        pb_emit_string(&pb, io_idx, io, offsetof(struct V10_IccIo, aid), aid ? aid : "");
    }
    send_pb_to_vendor(slot, TX_RADIO_ICC_IO_FOR_APP, &pb);
    pb_free(&pb);
}

static int sm_get(const char *fq_name, const char *inst_name, uint32_t *handle_out);

static void send_synthetic_sim_status_changed(RadioSlot *slot) {
    uint32_t fw_ind = get_fw_ind_handle(slot);
    if (fw_ind == 0) return;

    HidlParcelBuilder pb;
    pb_init(&pb);
    pb_write_iface_token(&pb, TOK_RADIO_IND_1_0);
    pb_write_i32(&pb, 0); /* RadioIndicationType::UNSOLICITED */
    send_pb_oneway(fw_ind, TX_IND_SIM_STATUS_CHANGED, &pb);
    pb_free(&pb);
}

static void send_synthetic_call_state_changed(RadioSlot *slot) {
    uint32_t fw_ind = get_fw_ind_handle(slot);
    if (fw_ind == 0) return;

    HidlParcelBuilder pb;
    pb_init(&pb);
    pb_write_iface_token(&pb, TOK_RADIO_IND_1_0);
    pb_write_i32(&pb, 0); /* RadioIndicationType::UNSOLICITED */
    send_pb_oneway(fw_ind, TX_IND_CALL_STATE_CHANGED, &pb);
    pb_free(&pb);
}

static uint32_t get_vendor_ims_handle(RadioSlot *slot) {
    pthread_mutex_lock(&slot->lock);
    uint32_t h = slot->vendor_ims_handle;
    pthread_mutex_unlock(&slot->lock);
    return h;
}

static void bind_vendor_ims_if_needed(RadioSlot *slot) {
    if (get_vendor_ims_handle(slot) != 0) return;
    const char *ims_inst = (slot->slot_idx == 0) ? "rildi" : "rildi2";
    uint32_t ih = 0;
    if (sm_get(TOK_HW_RADIO_IMS_1_0, ims_inst, &ih) != 0) {
        ALOGW("vendor %s/%s not available yet for slot%d",
              TOK_HW_RADIO_IMS_1_0, ims_inst, slot->slot_idx + 1);
        return;
    }
    pthread_mutex_lock(&slot->lock);
    if (slot->vendor_ims_handle == 0) {
        slot->vendor_ims_handle = ih;
        ih = 0;
    }
    pthread_mutex_unlock(&slot->lock);
    if (ih != 0) {
        binder_release_handle(ih);
    } else {
        ALOGI("bound vendor %s/%s (handle=%u) for slot%d",
              TOK_HW_RADIO_IMS_1_0, ims_inst, get_vendor_ims_handle(slot), slot->slot_idx + 1);
    }
}

static void send_radio_response_ack(RadioSlot *slot) {
    HidlParcelBuilder pb;
    pb_init(&pb);
    pb_write_iface_token(&pb, TOK_RADIO_1_0);
    (void)send_pb_to_vendor(slot, TX_RADIO_RESPONSE_ACK, &pb);
    pb_free(&pb);
}

static void send_ims_response_ack(RadioSlot *slot) {
    uint32_t ims_h = get_vendor_ims_handle(slot);
    if (ims_h == 0) return;
    HidlParcelBuilder pb;
    pb_init(&pb);
    pb_write_iface_token(&pb, TOK_HW_RADIO_IMS_1_0);
    int rc = send_pb_oneway(ims_h, TX_IMS_RESPONSE_ACK, &pb);
    pb_free(&pb);
    if (rc == -2) {
        ALOGE("Vendor rild died during IRadioIms responseAcknowledgement slot%d; exiting",
              slot->slot_idx + 1);
        exit(1);
    }
}

static int send_pb_to_vendor_ims(RadioSlot *slot, uint32_t code, HidlParcelBuilder *pb) {
    uint32_t ims_h = get_vendor_ims_handle(slot);
    if (ims_h == 0) return -1;
    int rc = send_pb_oneway(ims_h, code, pb);
    if (rc == -2) {
        ALOGE("Vendor rild died (BR_DEAD_REPLY IRadioIms slot%d code=%u); exiting",
              slot->slot_idx + 1, code);
        exit(1);
    }
    return rc;
}

static int32_t ims_pending_alloc(RadioSlot *slot, int32_t fw_serial, uint32_t fw_resp_code) {
    int32_t bserial = 0;
    pthread_mutex_lock(&slot->lock);
    for (int i = 0; i < MAX_IMS_PENDING; i++) {
        if (!slot->ims_pending[i].valid) {
            slot->ims_next_serial = (slot->ims_next_serial + 1U) & 0x0FFFU;
            bserial = (int32_t)(BRIDGE_IMS_SERIAL_BASE +
                                ((uint32_t)slot->slot_idx << 12) +
                                slot->ims_next_serial);
            slot->ims_pending[i].valid = true;
            slot->ims_pending[i].bridge_serial = bserial;
            slot->ims_pending[i].fw_serial = fw_serial;
            slot->ims_pending[i].fw_resp_code = fw_resp_code;
            break;
        }
    }
    pthread_mutex_unlock(&slot->lock);
    if (bserial == 0) {
        ALOGW("slot%d IMS pending request table full (fw_serial=%d resp=%u)",
              slot->slot_idx + 1, fw_serial, fw_resp_code);
    }
    return bserial;
}

static bool ims_pending_take(RadioSlot *slot, int32_t bridge_serial, ImsPendingReq *out) {
    bool found = false;
    pthread_mutex_lock(&slot->lock);
    for (int i = 0; i < MAX_IMS_PENDING; i++) {
        if (slot->ims_pending[i].valid &&
            slot->ims_pending[i].bridge_serial == bridge_serial) {
            *out = slot->ims_pending[i];
            slot->ims_pending[i].valid = false;
            found = true;
            break;
        }
    }
    pthread_mutex_unlock(&slot->lock);
    return found;
}

static void ims_pending_cancel(RadioSlot *slot, int32_t bridge_serial) {
    ImsPendingReq dummy;
    (void)ims_pending_take(slot, bridge_serial, &dummy);
}

static void emit_empty_current_calls_1_2(RadioSlot *slot, const struct RadioResponseInfo *in_info) {
    uint32_t fw_resp = get_fw_resp_handle(slot);
    if (fw_resp == 0) return;

    HidlParcelBuilder pb;
    pb_init(&pb);
    pb_write_iface_token(&pb, TOK_RADIO_RESP_1_2);
    struct RadioResponseInfo *oi = (struct RadioResponseInfo *)pb_alloc(&pb, sizeof(*oi));
    if (oi) { *oi = *in_info; pb_add_root_buf(&pb, oi, sizeof(*oi)); }
    struct hidl_vec_wire *out_vh = (struct hidl_vec_wire *)pb_alloc(&pb, sizeof(*out_vh));
    ssize_t out_vh_idx = pb_add_root_buf(&pb, out_vh, sizeof(*out_vh));
    (void)pb_emit_vec_field(&pb, out_vh_idx, out_vh, 0, 0, sizeof(struct V12_Call), NULL);
    send_pb_oneway(fw_resp, TX_RESP_GET_CURRENT_CALLS_1_2, &pb);
    pb_free(&pb);
}

static void emit_simple_radio_resp(RadioSlot *slot, uint32_t resp_code,
                                   const struct RadioResponseInfo *info) {
    uint32_t fw_resp = get_fw_resp_handle(slot);
    if (fw_resp == 0) return;

    HidlParcelBuilder pb;
    pb_init(&pb);
    pb_write_iface_token(&pb, TOK_RADIO_RESP_1_0);
    struct RadioResponseInfo *oi = (struct RadioResponseInfo *)pb_alloc(&pb, sizeof(*oi));
    if (oi) { *oi = *info; pb_add_root_buf(&pb, oi, sizeof(*oi)); }
    send_pb_oneway(fw_resp, resp_code, &pb);
    pb_free(&pb);
}

static void register_ims_response_functions(RadioSlot *slot, bool attach) {
    bind_vendor_ims_if_needed(slot);
    uint32_t ims_h = get_vendor_ims_handle(slot);
    if (ims_h == 0 || !slot->ims_resp_proxy || !slot->ims_ind_proxy) return;

    uint8_t req_data[64 + sizeof(struct flat_binder_object) * 2];
    size_t pos = 0;
    size_t tok_len = strlen(TOK_HW_RADIO_IMS_1_0) + 1;
    size_t tok_pad = ALIGN4(tok_len);
    memset(req_data, 0, sizeof(req_data));
    memcpy(req_data, TOK_HW_RADIO_IMS_1_0, tok_len);
    pos += tok_pad;

    binder_size_t req_offs[2];
    req_offs[0] = pos;
    struct flat_binder_object *out0 = (struct flat_binder_object *)(req_data + pos);
    out0->hdr.type = BINDER_TYPE_BINDER;
    out0->flags = 0x7fU | FLAT_BINDER_FLAG_ACCEPTS_FDS;
    out0->binder = (binder_uintptr_t)(attach ? slot->ims_resp_proxy : NULL);
    out0->cookie = (binder_uintptr_t)(attach ? slot->ims_resp_proxy : NULL);
    pos += sizeof(*out0);

    req_offs[1] = pos;
    struct flat_binder_object *out1 = (struct flat_binder_object *)(req_data + pos);
    out1->hdr.type = BINDER_TYPE_BINDER;
    out1->flags = 0x7fU | FLAT_BINDER_FLAG_ACCEPTS_FDS;
    out1->binder = (binder_uintptr_t)(attach ? slot->ims_ind_proxy : NULL);
    out1->cookie = (binder_uintptr_t)(attach ? slot->ims_ind_proxy : NULL);
    pos += sizeof(*out1);

    struct binder_transaction_data v_reply;
    bool got_reply = false;
    int rc = binder_transact_sg(ims_h, TX_IMS_SET_RESPONSE_FUNCTIONS, TF_ACCEPT_FDS,
                                req_data, pos, req_offs, sizeof(req_offs),
                                0, &v_reply, &got_reply);
    if (got_reply) binder_free_buffer(v_reply.data.ptr.buffer);
    if (rc == -2) {
        ALOGE("Vendor rild died during IRadioIms setResponseFunctionsHuawei slot%d; exiting",
              slot->slot_idx + 1);
        exit(1);
    }
    if (rc == 0) {
        ALOGI("setResponseFunctionsHuawei slot%d complete (attach=%d)",
              slot->slot_idx + 1, attach ? 1 : 0);
    } else {
        ALOGW("setResponseFunctionsHuawei slot%d failed rc=%d", slot->slot_idx + 1, rc);
    }
}

static bool try_route_ims_call_control(RadioSlot *slot, const struct binder_transaction_data *tr) {
    uint32_t ims_h = get_vendor_ims_handle(slot);
    if (ims_h == 0) return false;

    uint32_t ims_code = 0;
    uint32_t resp_code = 0;
    bool need_ims_active = true;
    bool allow_after_ims_end = false;
    bool has_i32_arg = false;
    bool has_bool_arg = false;
    bool has_str_arg = false;
    bool check_call_idx = false;
    bool pass_voice_call_type = false;

    switch (tr->code) {
        case TX_RADIO_HANGUP:
            ims_code = TX_IMS_HANGUP;
            resp_code = TX_RESP_HANGUP;
            has_i32_arg = true;
            check_call_idx = true;
            break;
        case TX_RADIO_HANGUP_WAITING_OR_BG:
            ims_code = TX_IMS_HANGUP_WAITING_OR_BG;
            resp_code = TX_RESP_HANGUP_WAITING_OR_BG;
            break;
        case TX_RADIO_HANGUP_FG_RESUME_BG:
            ims_code = TX_IMS_HANGUP_FG_RESUME_BG;
            resp_code = TX_RESP_HANGUP_FG_RESUME_BG;
            break;
        case TX_RADIO_SWITCH_WAITING_OR_HOLDING:
            ims_code = TX_IMS_SWITCH_WAITING_OR_HOLDING;
            resp_code = TX_RESP_SWITCH_WAITING_OR_HOLDING;
            break;
        case TX_RADIO_REJECT_CALL:
            ims_code = TX_IMS_REJECT_CALL;
            resp_code = TX_RESP_REJECT_CALL;
            break;
        case TX_RADIO_ACCEPT_CALL:
            ims_code = TX_IMS_ACCEPT_CALL;
            resp_code = TX_RESP_ACCEPT_CALL;
            pass_voice_call_type = true;
            break;
        case TX_RADIO_SEND_DTMF:
            ims_code = TX_IMS_SEND_DTMF;
            resp_code = TX_RESP_SEND_DTMF;
            has_str_arg = true;
            break;
        case TX_RADIO_START_DTMF:
            ims_code = TX_IMS_START_DTMF;
            resp_code = TX_RESP_START_DTMF;
            has_str_arg = true;
            break;
        case TX_RADIO_STOP_DTMF:
            ims_code = TX_IMS_STOP_DTMF;
            resp_code = TX_RESP_STOP_DTMF;
            break;
        case TX_RADIO_SET_MUTE:
            ims_code = TX_IMS_SET_MUTE;
            resp_code = TX_RESP_SET_MUTE;
            has_bool_arg = true;
            break;
        case TX_RADIO_GET_LAST_CALL_FAIL_CAUSE:
            ims_code = TX_IMS_GET_LAST_IMS_CALL_FAIL_CAUSE;
            resp_code = TX_RESP_GET_LAST_CALL_FAIL_CAUSE;
            allow_after_ims_end = true;
            break;
        default:
            return false;
    }

    pthread_mutex_lock(&slot->lock);
    bool has_ims = slot->has_ims_calls;
    bool last_ims = slot->last_call_was_ims;
    uint32_t mask = slot->ims_call_mask;
    pthread_mutex_unlock(&slot->lock);

    if (need_ims_active && !has_ims && !(allow_after_ims_end && last_ims)) {
        return false;
    }

    HidlParcelReader pr;
    pr_init(&pr, tr);
    int32_t fw_serial = 0;
    if (!pr_skip_iface_token(&pr) || !pr_read_i32(&pr, &fw_serial)) return false;

    int32_t arg_i32 = 0;
    bool arg_bool = false;
    const char *arg_str = "";

    if (has_i32_arg) {
        if (!pr_read_i32(&pr, &arg_i32)) return false;
        if (check_call_idx && (arg_i32 < 1 || arg_i32 > 31 || (mask & (1U << arg_i32)) == 0)) {
            return false;
        }
    } else if (has_bool_arg) {
        if (!pr_read_bool(&pr, &arg_bool)) return false;
    } else if (has_str_arg) {
        size_t s_idx = 0;
        const struct binder_buffer_object *s_bbo =
            pr_read_root_buf(&pr, sizeof(struct hidl_string_wire), &s_idx);
        if (!s_bbo || !s_bbo->buffer) return false;
        arg_str = pr_read_child_str(&pr, s_idx, 0, 0);
    }

    int32_t bserial = ims_pending_alloc(slot, fw_serial, resp_code);
    if (bserial == 0) return false;

    HidlParcelBuilder pb;
    pb_init(&pb);
    pb_write_iface_token(&pb, TOK_HW_RADIO_IMS_1_0);
    pb_write_i32(&pb, bserial);
    if (has_i32_arg) {
        pb_write_i32(&pb, arg_i32);
    } else if (pass_voice_call_type) {
        pb_write_i32(&pb, 0); /* IMS voice call type */
    } else if (has_bool_arg) {
        pb_write_bool(&pb, arg_bool);
    } else if (has_str_arg) {
        struct hidl_string_wire *sw = (struct hidl_string_wire *)pb_alloc(&pb, sizeof(*sw));
        ssize_t sw_idx = pb_add_root_buf(&pb, sw, sizeof(*sw));
        if (sw && sw_idx >= 0) {
            pb_emit_string(&pb, sw_idx, sw, 0, arg_str);
        }
    }

    int rc = send_pb_to_vendor_ims(slot, ims_code, &pb);
    pb_free(&pb);
    if (rc != 0) {
        ims_pending_cancel(slot, bserial);
        return false;
    }
    ALOGI("slot%d routed IRadio code=%u -> IRadioIms code=%u (fw_serial=%d bserial=%d arg=%d)",
          slot->slot_idx + 1, tr->code, ims_code, fw_serial, bserial, arg_i32);
    return true;
}

static bool try_remap_send_ims_sms(RadioSlot *slot, const struct binder_transaction_data *tr) {
    HidlParcelReader pr;
    pr_init(&pr, tr);
    int32_t fw_serial = 0;
    if (!pr_skip_iface_token(&pr) || !pr_read_i32(&pr, &fw_serial)) return false;

    size_t msg_idx = 0;
    const struct binder_buffer_object *msg_bbo =
        pr_read_root_buf(&pr, sizeof(struct V10_ImsSmsMessage), &msg_idx);
    if (!msg_bbo || !msg_bbo->buffer || msg_idx >= pr.num_offsets ||
        msg_bbo->length != sizeof(struct V10_ImsSmsMessage)) return false;

    const struct V10_ImsSmsMessage *in_msg =
        (const struct V10_ImsSmsMessage *)(uintptr_t)msg_bbo->buffer;
    if (in_msg->tech != 0 && in_msg->tech != 1) return false;

    struct V10_ImsSmsMessage mod_msg = *in_msg;
    /* AOSP RadioTechnologyFamily is 0=THREE_GPP, 1=THREE_GPP2; Huawei rild expects 1=GSM, 2=CDMA */
    mod_msg.tech = (in_msg->tech == 0) ? 1 : 2;

    uint8_t *data_copy = (uint8_t *)malloc(tr->data_size);
    if (!data_copy) return false;
    memcpy(data_copy, (const void *)(uintptr_t)tr->data.ptr.buffer, tr->data_size);
    struct binder_buffer_object *bbo_copy =
        (struct binder_buffer_object *)(data_copy + pr.offsets[msg_idx]);
    bbo_copy->buffer = (binder_uintptr_t)&mod_msg;

    binder_size_t sg_sz = compute_sg_buffers_size(data_copy, pr.offsets, pr.num_offsets);
    bool is_oneway = (tr->flags & TF_ONE_WAY) != 0;
    bool dummy = false;
    int rc = binder_transact_sg(slot->vendor_radio_handle, tr->code,
                                is_oneway ? TF_ONE_WAY : TF_ACCEPT_FDS,
                                data_copy, tr->data_size,
                                pr.offsets, tr->offsets_size, sg_sz,
                                NULL, &dummy);
    free(data_copy);
    if (rc == -2) {
        ALOGE("Vendor rild died (BR_DEAD_REPLY slot%d sendImsSms); exiting for init restart",
              slot->slot_idx + 1);
        if (!is_oneway) send_status_reply(-32);
        exit(1);
    }
    if (!is_oneway && rc != 0) send_status_reply(-22);
    ALOGI("slot%d sendImsSms remap tech %d->%d (serial=%d rc=%d)",
          slot->slot_idx + 1, in_msg->tech, mod_msg.tech, fw_serial, rc);
    return true;
}

static void handle_vendor_ims_response(RadioSlot *slot, const struct binder_transaction_data *tr) {
    HidlParcelReader pr;
    pr_init(&pr, tr);
    if (!pr_skip_iface_token(&pr)) return;

    size_t info_idx = 0;
    const struct binder_buffer_object *info_bbo =
        pr_read_root_buf(&pr, sizeof(struct RadioResponseInfo), &info_idx);
    if (!info_bbo || !info_bbo->buffer) return;
    const struct RadioResponseInfo *in_info =
        (const struct RadioResponseInfo *)(uintptr_t)info_bbo->buffer;

    if (in_info->type == 2) { /* RadioResponseType::SOLICITED_ACK_EXP */
        send_ims_response_ack(slot);
    }

    ImsPendingReq req;
    if (!ims_pending_take(slot, in_info->serial, &req)) {
        ALOGW("slot%d unmatched IRadioImsResponse code=%u serial=%d",
              slot->slot_idx + 1, tr->code, in_info->serial);
        return;
    }

    struct RadioResponseInfo out_info = *in_info;
    out_info.type = 0; /* already ACKed on IRadioIms if SOLICITED_ACK_EXP */
    out_info.serial = req.fw_serial;

    if (tr->code == TX_IMS_RESP_GET_CURRENT_IMS_CALLS) {
        size_t vh_idx = 0;
        const struct binder_buffer_object *vh_bbo =
            pr_read_root_buf(&pr, sizeof(struct hidl_vec_wire), &vh_idx);
        if (!vh_bbo || !vh_bbo->buffer) {
            emit_empty_current_calls_1_2(slot, &out_info);
            return;
        }
        uint32_t ccnt = 0;
        size_t in_c_idx = (size_t)-1;
        const uint8_t *in_c = pr_read_child_vec(&pr, vh_idx,
                                                (const uint8_t *)(uintptr_t)vh_bbo->buffer,
                                                0, 0, sizeof(struct Hw_RILImsCall),
                                                &ccnt, &in_c_idx);
        if (!in_c) ccnt = 0;

        uint32_t mask = 0;
        for (uint32_t i = 0; i < ccnt; i++) {
            const struct Hw_RILImsCall *sc =
                (const struct Hw_RILImsCall *)(in_c + i * sizeof(*sc));
            if (sc->index >= 1 && sc->index <= 31) mask |= (1U << sc->index);
            ALOGI("slot%d IMS call[%u]: state=%d index=%d isMT=%u isVoice=%u",
                  slot->slot_idx + 1, i, sc->state, sc->index, sc->isMT, sc->isVoice);
        }
        pthread_mutex_lock(&slot->lock);
        slot->ims_call_mask = mask;
        slot->has_ims_calls = (ccnt > 0);
        if (ccnt > 0) slot->last_call_was_ims = true;
        pthread_mutex_unlock(&slot->lock);

        uint32_t fw_resp = get_fw_resp_handle(slot);
        if (fw_resp == 0) return;

        HidlParcelBuilder pb;
        pb_init(&pb);
        pb_write_iface_token(&pb, TOK_RADIO_RESP_1_2);
        struct RadioResponseInfo *oi = (struct RadioResponseInfo *)pb_alloc(&pb, sizeof(*oi));
        if (oi) { *oi = out_info; pb_add_root_buf(&pb, oi, sizeof(*oi)); }

        struct hidl_vec_wire *out_vh = (struct hidl_vec_wire *)pb_alloc(&pb, sizeof(*out_vh));
        ssize_t out_vh_idx = pb_add_root_buf(&pb, out_vh, sizeof(*out_vh));
        void *out_c = NULL;
        ssize_t out_c_idx = pb_emit_vec_field(&pb, out_vh_idx, out_vh, 0,
                                              ccnt, sizeof(struct V12_Call), &out_c);
        for (uint32_t i = 0; out_c && i < ccnt; i++) {
            size_t ioff = i * sizeof(struct Hw_RILImsCall);
            size_t ooff = i * sizeof(struct V12_Call);
            const struct Hw_RILImsCall *sc = (const struct Hw_RILImsCall *)(in_c + ioff);
            struct V12_Call *dc = (struct V12_Call *)((uint8_t *)out_c + ooff);
            memset(dc, 0, sizeof(*dc));
            dc->base.state = sc->state;
            dc->base.index = sc->index;
            dc->base.toa = sc->toa;
            dc->base.isMpty = sc->isMpty;
            dc->base.isMT = sc->isMT;
            dc->base.als = sc->als;
            dc->base.isVoice = sc->isVoice;
            dc->base.isVoicePrivacy = sc->isVoicePrivacy;
            dc->base.numberPresentation = sc->numberPresentation;
            dc->base.namePresentation = sc->namePresentation;
            dc->audioQuality = 0;
            pb_emit_string(&pb, out_c_idx, out_c, ooff + offsetof(struct V10_Call, number),
                           pr_read_child_str(&pr, in_c_idx,
                                             offsetof(struct Hw_RILImsCall, number), ioff));
            pb_emit_string(&pb, out_c_idx, out_c, ooff + offsetof(struct V10_Call, name),
                           pr_read_child_str(&pr, in_c_idx,
                                             offsetof(struct Hw_RILImsCall, name), ioff));
            (void)pb_emit_vec_field(&pb, out_c_idx, out_c,
                                    ooff + offsetof(struct V10_Call, uusInfo),
                                    0, sizeof(struct V10_UusInfo), NULL);
        }
        send_pb_oneway(fw_resp, TX_RESP_GET_CURRENT_CALLS_1_2, &pb);
        pb_free(&pb);
        return;
    }

    if (tr->code == TX_IMS_RESP_RSP_MSG) {
        int32_t msg_id = 0;
        if (!pr_read_i32(&pr, &msg_id)) return;
        size_t pay_idx = 0;
        const struct binder_buffer_object *pay_bbo =
            pr_read_root_buf(&pr, sizeof(struct Hw_RspMsgPayload), &pay_idx);
        const struct Hw_RspMsgPayload *pay =
            (pay_bbo && pay_bbo->buffer)
                ? (const struct Hw_RspMsgPayload *)(uintptr_t)pay_bbo->buffer
                : NULL;
        if (msg_id == HW_IMS_REQ_GET_LAST_CALL_FAIL_CAUSE) {
            uint32_t fw_resp = get_fw_resp_handle(slot);
            if (fw_resp == 0) return;
            HidlParcelBuilder pb;
            pb_init(&pb);
            pb_write_iface_token(&pb, TOK_RADIO_RESP_1_0);
            struct RadioResponseInfo *oi = (struct RadioResponseInfo *)pb_alloc(&pb, sizeof(*oi));
            if (oi) { *oi = out_info; pb_add_root_buf(&pb, oi, sizeof(*oi)); }
            struct V10_LastCallFailCauseInfo *fc =
                (struct V10_LastCallFailCauseInfo *)pb_alloc(&pb, sizeof(*fc));
            ssize_t fc_idx = pb_add_root_buf(&pb, fc, sizeof(*fc));
            if (fc && fc_idx >= 0) {
                memset(fc, 0, sizeof(*fc));
                fc->causeCode = pay ? pay->causeOrCode : 16;
                const char *vc = pay ? pr_read_child_str(&pr, pay_idx,
                                                         offsetof(struct Hw_RspMsgPayload, strData), 0)
                                     : "";
                pb_emit_string(&pb, fc_idx, fc,
                               offsetof(struct V10_LastCallFailCauseInfo, vendorCause), vc);
            }
            send_pb_oneway(fw_resp, TX_RESP_GET_LAST_CALL_FAIL_CAUSE, &pb);
            pb_free(&pb);
            return;
        }
        if (msg_id == HW_IMS_REQ_ACCEPT_CALL) {
            emit_simple_radio_resp(slot, TX_RESP_ACCEPT_CALL, &out_info);
            return;
        }
        emit_simple_radio_resp(slot, req.fw_resp_code, &out_info);
        return;
    }

    if (tr->code == TX_IMS_RESP_GET_LAST_CALL_FAIL_CAUSE) {
        size_t fc_idx = 0;
        const struct binder_buffer_object *fc_bbo =
            pr_read_root_buf(&pr, sizeof(struct V10_LastCallFailCauseInfo), &fc_idx);
        const struct V10_LastCallFailCauseInfo *in_fc =
            (fc_bbo && fc_bbo->buffer)
                ? (const struct V10_LastCallFailCauseInfo *)(uintptr_t)fc_bbo->buffer
                : NULL;
        uint32_t fw_resp = get_fw_resp_handle(slot);
        if (fw_resp == 0) return;
        HidlParcelBuilder pb;
        pb_init(&pb);
        pb_write_iface_token(&pb, TOK_RADIO_RESP_1_0);
        struct RadioResponseInfo *oi = (struct RadioResponseInfo *)pb_alloc(&pb, sizeof(*oi));
        if (oi) { *oi = out_info; pb_add_root_buf(&pb, oi, sizeof(*oi)); }
        struct V10_LastCallFailCauseInfo *fc =
            (struct V10_LastCallFailCauseInfo *)pb_alloc(&pb, sizeof(*fc));
        ssize_t out_fc_idx = pb_add_root_buf(&pb, fc, sizeof(*fc));
        if (fc && out_fc_idx >= 0) {
            memset(fc, 0, sizeof(*fc));
            fc->causeCode = in_fc ? in_fc->causeCode : 16;
            const char *vc = in_fc
                                 ? pr_read_child_str(&pr, fc_idx,
                                                     offsetof(struct V10_LastCallFailCauseInfo, vendorCause), 0)
                                 : "";
            pb_emit_string(&pb, out_fc_idx, fc,
                           offsetof(struct V10_LastCallFailCauseInfo, vendorCause), vc);
        }
        send_pb_oneway(fw_resp, TX_RESP_GET_LAST_CALL_FAIL_CAUSE, &pb);
        pb_free(&pb);
        return;
    }

    /* Simple void responses: always use req.fw_resp_code (avoids vendor_libril ICF bug on hangup FG/BG) */
    switch (tr->code) {
        case TX_IMS_RESP_HANGUP:
        case TX_IMS_RESP_SWITCH_WAITING_OR_HOLDING:
        case TX_IMS_RESP_HANGUP_FG_RESUME_BG:
        case TX_IMS_RESP_HANGUP_WAITING_OR_BG:
        case TX_IMS_RESP_REJECT_CALL:
        case TX_IMS_RESP_SEND_DTMF:
        case TX_IMS_RESP_START_DTMF:
        case TX_IMS_RESP_STOP_DTMF:
        case TX_IMS_RESP_SET_MUTE:
            emit_simple_radio_resp(slot, req.fw_resp_code, &out_info);
            break;
        default:
            ALOGW("slot%d unhandled IRadioImsResponse code=%u (fw_resp=%u)",
                  slot->slot_idx + 1, tr->code, req.fw_resp_code);
            break;
    }
}

static void handle_vendor_ims_indication(RadioSlot *slot, const struct binder_transaction_data *tr) {
    HidlParcelReader pr;
    pr_init(&pr, tr);
    int32_t ind_type = 0;
    if (!pr_skip_iface_token(&pr) || !pr_read_i32(&pr, &ind_type)) return;

    if (ind_type == 1) { /* RadioIndicationType::UNSOLICITED_ACK_EXP */
        send_ims_response_ack(slot);
    }

    if (tr->code != TX_IMS_IND_UNSOL_MSG) return;
    int32_t msg_id = 0;
    if (!pr_read_i32(&pr, &msg_id)) return;

    if (msg_id == HW_IMS_UNSOL_CALL_STATE_CHANGED ||
        msg_id == HW_IMS_UNSOL_CALL_RING_BACK_TONE ||
        msg_id == HW_IMS_UNSOL_CS_REDIAL ||
        msg_id == HW_IMS_UNSOL_SRVCC) {
        ALOGI("slot%d IRadioIms UnsolMsg msgId=%d -> callStateChanged",
              slot->slot_idx + 1, msg_id);
        send_synthetic_call_state_changed(slot);
    }
}

/* ---- Struct Upgrade / Downgrade Translators ---- */

static void upgrade_signal_strength(const struct V10_SignalStrength *in,
                                    struct V14_SignalStrength *out) {
    memset(out, 0, sizeof(*out));
    out->gsm = in->gw;
    out->cdma = in->cdma;
    out->evdo = in->evdo;
    out->lte = in->lte;

    out->tdscdma.signalStrength = 99;
    out->tdscdma.bitErrorRate = 99;
    out->tdscdma.rscp = (in->tdScdma.rscp > 0 && in->tdScdma.rscp != INT32_MAX_VAL)
                            ? in->tdScdma.rscp
                            : 255;

    out->wcdma.base.signalStrength = in->gw.signalStrength;
    out->wcdma.base.bitErrorRate = in->gw.bitErrorRate;
    out->wcdma.rscp = 255;
    out->wcdma.ecno = 255;

    out->nr.ssRsrp = INT32_MAX_VAL;
    out->nr.ssRsrq = INT32_MAX_VAL;
    out->nr.ssSinr = INT32_MAX_VAL;
    out->nr.csiRsrp = INT32_MAX_VAL;
    out->nr.csiRsrq = INT32_MAX_VAL;
    out->nr.csiSinr = INT32_MAX_VAL;
}

static void convert_dp14_to_dp10(HidlParcelBuilder *pb, ssize_t out_parent_idx,
                                 const HidlParcelReader *pr, size_t in_parent_idx,
                                 const uint8_t *in_base, size_t in_elem_off,
                                 struct V10_DataProfileInfo *dp10, size_t out_elem_off) {
    const struct V14_DataProfileInfo *dp14 =
        (const struct V14_DataProfileInfo *)(in_base + in_elem_off);

    memset(dp10, 0, sizeof(*dp10));
    dp10->profileId = dp14->profileId;
    dp10->authType = dp14->authType;
    dp10->type = dp14->type;
    dp10->maxConnsTime = dp14->maxConnsTime;
    dp10->maxConns = dp14->maxConns;
    dp10->waitTime = dp14->waitTime;
    dp10->enabled = dp14->enabled ? 1U : 0U;
    dp10->supportedApnTypesBitmap = dp14->supportedApnTypesBitmap;
    dp10->bearerBitmap = dp14->bearerBitmap & ~(1 << 20);
    dp10->mtu = dp14->mtu;
    dp10->mvnoType = 0;

    uint8_t *out_base = (uint8_t *)dp10 - out_elem_off;
    pb_emit_string(pb, out_parent_idx, out_base, out_elem_off + offsetof(struct V10_DataProfileInfo, apn),
                   pr_read_child_str(pr, in_parent_idx, offsetof(struct V14_DataProfileInfo, apn), in_elem_off));
    pb_emit_string(pb, out_parent_idx, out_base, out_elem_off + offsetof(struct V10_DataProfileInfo, protocol),
                   pdp_type_to_str(dp14->protocol));
    pb_emit_string(pb, out_parent_idx, out_base, out_elem_off + offsetof(struct V10_DataProfileInfo, roamingProtocol),
                   pdp_type_to_str(dp14->roamingProtocol));
    pb_emit_string(pb, out_parent_idx, out_base, out_elem_off + offsetof(struct V10_DataProfileInfo, user),
                   pr_read_child_str(pr, in_parent_idx, offsetof(struct V14_DataProfileInfo, user), in_elem_off));
    pb_emit_string(pb, out_parent_idx, out_base, out_elem_off + offsetof(struct V10_DataProfileInfo, password),
                   pr_read_child_str(pr, in_parent_idx, offsetof(struct V14_DataProfileInfo, password), in_elem_off));
    pb_emit_string(pb, out_parent_idx, out_base, out_elem_off + offsetof(struct V10_DataProfileInfo, mvnoMatchData),
                   "");
}

static void emit_space_split_str_vec(HidlParcelBuilder *pb, ssize_t parent_idx,
                                     void *parent_buf, size_t field_off, const char *str) {
    if (!str) str = "";
    uint32_t count = 0;
    const char *p = str;
    while (*p) {
        while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
        if (!*p) break;
        count++;
        while (*p && *p != ' ' && *p != '\t' && *p != '\r' && *p != '\n') p++;
    }

    void *elems_buf = NULL;
    ssize_t vec_idx = pb_emit_vec_field(pb, parent_idx, parent_buf, field_off,
                                        count, sizeof(struct hidl_string_wire), &elems_buf);
    if (count == 0 || vec_idx < 0 || !elems_buf) return;

    char *scratch = (char *)malloc(strlen(str) + 1);
    if (!scratch) {
        pb->oom = true;
        return;
    }
    memcpy(scratch, str, strlen(str) + 1);

    uint32_t idx = 0;
    char *s = scratch;
    while (*s && idx < count) {
        while (*s == ' ' || *s == '\t' || *s == '\r' || *s == '\n') s++;
        if (!*s) break;
        char *tok = s;
        while (*s && *s != ' ' && *s != '\t' && *s != '\r' && *s != '\n') s++;
        if (*s) *s++ = '\0';
        pb_emit_string(pb, vec_idx, elems_buf, (size_t)idx * sizeof(struct hidl_string_wire), tok);
        idx++;
    }
    free(scratch);
}

static void convert_sdc10_to_sdc14(HidlParcelBuilder *pb, ssize_t out_parent_idx,
                                   void *out_parent_buf, size_t out_elem_off,
                                   const HidlParcelReader *pr, size_t in_parent_idx,
                                   const uint8_t *in_buf, size_t in_elem_off) {
    const struct V10_SetupDataCallResult *in =
        (const struct V10_SetupDataCallResult *)(in_buf + in_elem_off);
    struct V14_SetupDataCallResult *out =
        (struct V14_SetupDataCallResult *)((uint8_t *)out_parent_buf + out_elem_off);

    memset(out, 0, sizeof(*out));
    out->cause = in->status;
    out->suggestedRetryTime = in->suggestedRetryTime;
    out->cid = in->cid;
    out->active = in->active;
    out->type = pdp_str_to_type(
        pr_read_child_str(pr, in_parent_idx, offsetof(struct V10_SetupDataCallResult, type), in_elem_off));
    out->mtu = in->mtu;

    pb_emit_string(pb, out_parent_idx, out_parent_buf,
                   out_elem_off + offsetof(struct V14_SetupDataCallResult, ifname),
                   pr_read_child_str(pr, in_parent_idx, offsetof(struct V10_SetupDataCallResult, ifname), in_elem_off));
    emit_space_split_str_vec(pb, out_parent_idx, out_parent_buf,
                             out_elem_off + offsetof(struct V14_SetupDataCallResult, addresses),
                             pr_read_child_str(pr, in_parent_idx, offsetof(struct V10_SetupDataCallResult, addresses), in_elem_off));
    emit_space_split_str_vec(pb, out_parent_idx, out_parent_buf,
                             out_elem_off + offsetof(struct V14_SetupDataCallResult, dnses),
                             pr_read_child_str(pr, in_parent_idx, offsetof(struct V10_SetupDataCallResult, dnses), in_elem_off));
    emit_space_split_str_vec(pb, out_parent_idx, out_parent_buf,
                             out_elem_off + offsetof(struct V14_SetupDataCallResult, gateways),
                             pr_read_child_str(pr, in_parent_idx, offsetof(struct V10_SetupDataCallResult, gateways), in_elem_off));
    emit_space_split_str_vec(pb, out_parent_idx, out_parent_buf,
                             out_elem_off + offsetof(struct V14_SetupDataCallResult, pcscf),
                             pr_read_child_str(pr, in_parent_idx, offsetof(struct V10_SetupDataCallResult, pcscf), in_elem_off));
}

static void convert_ci_gsm_10_to_12(HidlParcelBuilder *pb, ssize_t out_parent_idx,
                                    void *out_parent_buf, size_t out_off,
                                    const HidlParcelReader *pr, size_t in_parent_idx,
                                    const uint8_t *in_buf, size_t in_off) {
    struct V12_CellIdentityGsm *dst =
        (struct V12_CellIdentityGsm *)((uint8_t *)out_parent_buf + out_off);
    const struct V10_CellIdentityGsm *src =
        (const struct V10_CellIdentityGsm *)(in_buf + in_off);
    memset(dst, 0, sizeof(*dst));
    dst->base = *src;
    pb_emit_string(pb, out_parent_idx, out_parent_buf,
                   out_off + offsetof(struct V12_CellIdentityGsm, base.mcc),
                   pr_read_child_str(pr, in_parent_idx, offsetof(struct V10_CellIdentityGsm, mcc), in_off));
    pb_emit_string(pb, out_parent_idx, out_parent_buf,
                   out_off + offsetof(struct V12_CellIdentityGsm, base.mnc),
                   pr_read_child_str(pr, in_parent_idx, offsetof(struct V10_CellIdentityGsm, mnc), in_off));
    pb_emit_string(pb, out_parent_idx, out_parent_buf,
                   out_off + offsetof(struct V12_CellIdentityGsm, operatorNames.alphaLong), "");
    pb_emit_string(pb, out_parent_idx, out_parent_buf,
                   out_off + offsetof(struct V12_CellIdentityGsm, operatorNames.alphaShort), "");
}

static void convert_ci_wcdma_10_to_12(HidlParcelBuilder *pb, ssize_t out_parent_idx,
                                      void *out_parent_buf, size_t out_off,
                                      const HidlParcelReader *pr, size_t in_parent_idx,
                                      const uint8_t *in_buf, size_t in_off) {
    struct V12_CellIdentityWcdma *dst =
        (struct V12_CellIdentityWcdma *)((uint8_t *)out_parent_buf + out_off);
    const struct V10_CellIdentityWcdma *src =
        (const struct V10_CellIdentityWcdma *)(in_buf + in_off);
    memset(dst, 0, sizeof(*dst));
    dst->base = *src;
    pb_emit_string(pb, out_parent_idx, out_parent_buf,
                   out_off + offsetof(struct V12_CellIdentityWcdma, base.mcc),
                   pr_read_child_str(pr, in_parent_idx, offsetof(struct V10_CellIdentityWcdma, mcc), in_off));
    pb_emit_string(pb, out_parent_idx, out_parent_buf,
                   out_off + offsetof(struct V12_CellIdentityWcdma, base.mnc),
                   pr_read_child_str(pr, in_parent_idx, offsetof(struct V10_CellIdentityWcdma, mnc), in_off));
    pb_emit_string(pb, out_parent_idx, out_parent_buf,
                   out_off + offsetof(struct V12_CellIdentityWcdma, operatorNames.alphaLong), "");
    pb_emit_string(pb, out_parent_idx, out_parent_buf,
                   out_off + offsetof(struct V12_CellIdentityWcdma, operatorNames.alphaShort), "");
}

static void convert_ci_cdma_10_to_12(HidlParcelBuilder *pb, ssize_t out_parent_idx,
                                     void *out_parent_buf, size_t out_off,
                                     const uint8_t *in_buf, size_t in_off) {
    struct V12_CellIdentityCdma *dst =
        (struct V12_CellIdentityCdma *)((uint8_t *)out_parent_buf + out_off);
    const struct V10_CellIdentityCdma *src =
        (const struct V10_CellIdentityCdma *)(in_buf + in_off);
    memset(dst, 0, sizeof(*dst));
    dst->base = *src;
    pb_emit_string(pb, out_parent_idx, out_parent_buf,
                   out_off + offsetof(struct V12_CellIdentityCdma, operatorNames.alphaLong), "");
    pb_emit_string(pb, out_parent_idx, out_parent_buf,
                   out_off + offsetof(struct V12_CellIdentityCdma, operatorNames.alphaShort), "");
}

static void convert_ci_lte_10_to_12(HidlParcelBuilder *pb, ssize_t out_parent_idx,
                                    void *out_parent_buf, size_t out_off,
                                    const HidlParcelReader *pr, size_t in_parent_idx,
                                    const uint8_t *in_buf, size_t in_off) {
    struct V12_CellIdentityLte *dst =
        (struct V12_CellIdentityLte *)((uint8_t *)out_parent_buf + out_off);
    const struct V10_CellIdentityLte *src =
        (const struct V10_CellIdentityLte *)(in_buf + in_off);
    memset(dst, 0, sizeof(*dst));
    dst->base = *src;
    dst->bandwidth = INT32_MAX_VAL;
    pb_emit_string(pb, out_parent_idx, out_parent_buf,
                   out_off + offsetof(struct V12_CellIdentityLte, base.mcc),
                   pr_read_child_str(pr, in_parent_idx, offsetof(struct V10_CellIdentityLte, mcc), in_off));
    pb_emit_string(pb, out_parent_idx, out_parent_buf,
                   out_off + offsetof(struct V12_CellIdentityLte, base.mnc),
                   pr_read_child_str(pr, in_parent_idx, offsetof(struct V10_CellIdentityLte, mnc), in_off));
    pb_emit_string(pb, out_parent_idx, out_parent_buf,
                   out_off + offsetof(struct V12_CellIdentityLte, operatorNames.alphaLong), "");
    pb_emit_string(pb, out_parent_idx, out_parent_buf,
                   out_off + offsetof(struct V12_CellIdentityLte, operatorNames.alphaShort), "");
}

static void convert_ci_tds_10_to_12(HidlParcelBuilder *pb, ssize_t out_parent_idx,
                                    void *out_parent_buf, size_t out_off,
                                    const HidlParcelReader *pr, size_t in_parent_idx,
                                    const uint8_t *in_buf, size_t in_off) {
    struct V12_CellIdentityTdscdma *dst =
        (struct V12_CellIdentityTdscdma *)((uint8_t *)out_parent_buf + out_off);
    const struct V10_CellIdentityTdscdma *src =
        (const struct V10_CellIdentityTdscdma *)(in_buf + in_off);
    memset(dst, 0, sizeof(*dst));
    dst->base = *src;
    dst->uarfcn = INT32_MAX_VAL;
    pb_emit_string(pb, out_parent_idx, out_parent_buf,
                   out_off + offsetof(struct V12_CellIdentityTdscdma, base.mcc),
                   pr_read_child_str(pr, in_parent_idx, offsetof(struct V10_CellIdentityTdscdma, mcc), in_off));
    pb_emit_string(pb, out_parent_idx, out_parent_buf,
                   out_off + offsetof(struct V12_CellIdentityTdscdma, base.mnc),
                   pr_read_child_str(pr, in_parent_idx, offsetof(struct V10_CellIdentityTdscdma, mnc), in_off));
    pb_emit_string(pb, out_parent_idx, out_parent_buf,
                   out_off + offsetof(struct V12_CellIdentityTdscdma, operatorNames.alphaLong), "");
    pb_emit_string(pb, out_parent_idx, out_parent_buf,
                   out_off + offsetof(struct V12_CellIdentityTdscdma, operatorNames.alphaShort), "");
}

static void convert_cell_identity_union_10_to_12(HidlParcelBuilder *pb, ssize_t out_parent_idx,
                                                 void *out_parent_buf, size_t ci_off,
                                                 const HidlParcelReader *pr, size_t in_parent_idx,
                                                 const uint8_t *in_buf, size_t in_ci_off) {
    const struct V10_CellIdentity *src_ci = (const struct V10_CellIdentity *)(in_buf + in_ci_off);
    struct V10_CellIdentity *dst_ci = (struct V10_CellIdentity *)((uint8_t *)out_parent_buf + ci_off);
    dst_ci->cellInfoType = src_ci->cellInfoType;

    /* GSM */
    uint32_t cnt = 0;
    size_t v_in_idx = (size_t)-1;
    const uint8_t *v_in = pr_read_child_vec(pr, in_parent_idx, in_buf,
                                            offsetof(struct V10_CellIdentity, cellIdentityGsm),
                                            in_ci_off, sizeof(struct V10_CellIdentityGsm),
                                            &cnt, &v_in_idx);
    void *v_out = NULL;
    ssize_t v_out_idx = pb_emit_vec_field(pb, out_parent_idx, out_parent_buf,
                                          ci_off + offsetof(struct V10_CellIdentity, cellIdentityGsm),
                                          v_in ? cnt : 0, sizeof(struct V12_CellIdentityGsm), &v_out);
    for (uint32_t i = 0; v_in && v_out && i < cnt; i++) {
        convert_ci_gsm_10_to_12(pb, v_out_idx, v_out, i * sizeof(struct V12_CellIdentityGsm),
                                pr, v_in_idx, v_in, i * sizeof(struct V10_CellIdentityGsm));
    }

    /* WCDMA */
    v_in = pr_read_child_vec(pr, in_parent_idx, in_buf,
                             offsetof(struct V10_CellIdentity, cellIdentityWcdma),
                             in_ci_off, sizeof(struct V10_CellIdentityWcdma), &cnt, &v_in_idx);
    v_out_idx = pb_emit_vec_field(pb, out_parent_idx, out_parent_buf,
                                  ci_off + offsetof(struct V10_CellIdentity, cellIdentityWcdma),
                                  v_in ? cnt : 0, sizeof(struct V12_CellIdentityWcdma), &v_out);
    for (uint32_t i = 0; v_in && v_out && i < cnt; i++) {
        convert_ci_wcdma_10_to_12(pb, v_out_idx, v_out, i * sizeof(struct V12_CellIdentityWcdma),
                                  pr, v_in_idx, v_in, i * sizeof(struct V10_CellIdentityWcdma));
    }

    /* CDMA */
    v_in = pr_read_child_vec(pr, in_parent_idx, in_buf,
                             offsetof(struct V10_CellIdentity, cellIdentityCdma),
                             in_ci_off, sizeof(struct V10_CellIdentityCdma), &cnt, &v_in_idx);
    v_out_idx = pb_emit_vec_field(pb, out_parent_idx, out_parent_buf,
                                  ci_off + offsetof(struct V10_CellIdentity, cellIdentityCdma),
                                  v_in ? cnt : 0, sizeof(struct V12_CellIdentityCdma), &v_out);
    for (uint32_t i = 0; v_in && v_out && i < cnt; i++) {
        convert_ci_cdma_10_to_12(pb, v_out_idx, v_out, i * sizeof(struct V12_CellIdentityCdma),
                                 v_in, i * sizeof(struct V10_CellIdentityCdma));
    }

    /* LTE */
    v_in = pr_read_child_vec(pr, in_parent_idx, in_buf,
                             offsetof(struct V10_CellIdentity, cellIdentityLte),
                             in_ci_off, sizeof(struct V10_CellIdentityLte), &cnt, &v_in_idx);
    v_out_idx = pb_emit_vec_field(pb, out_parent_idx, out_parent_buf,
                                  ci_off + offsetof(struct V10_CellIdentity, cellIdentityLte),
                                  v_in ? cnt : 0, sizeof(struct V12_CellIdentityLte), &v_out);
    for (uint32_t i = 0; v_in && v_out && i < cnt; i++) {
        convert_ci_lte_10_to_12(pb, v_out_idx, v_out, i * sizeof(struct V12_CellIdentityLte),
                                pr, v_in_idx, v_in, i * sizeof(struct V10_CellIdentityLte));
    }

    /* TD-SCDMA */
    v_in = pr_read_child_vec(pr, in_parent_idx, in_buf,
                             offsetof(struct V10_CellIdentity, cellIdentityTdscdma),
                             in_ci_off, sizeof(struct V10_CellIdentityTdscdma), &cnt, &v_in_idx);
    v_out_idx = pb_emit_vec_field(pb, out_parent_idx, out_parent_buf,
                                  ci_off + offsetof(struct V10_CellIdentity, cellIdentityTdscdma),
                                  v_in ? cnt : 0, sizeof(struct V12_CellIdentityTdscdma), &v_out);
    for (uint32_t i = 0; v_in && v_out && i < cnt; i++) {
        convert_ci_tds_10_to_12(pb, v_out_idx, v_out, i * sizeof(struct V12_CellIdentityTdscdma),
                                pr, v_in_idx, v_in, i * sizeof(struct V10_CellIdentityTdscdma));
    }
}

/* ---- IRadio Request Translators (Framework -> Bridge -> Vendor rild) ---- */

static void handle_set_response_functions(RadioSlot *slot, const struct binder_transaction_data *tr) {
    HidlParcelReader pr;
    pr_init(&pr, tr);
    if (!pr_skip_iface_token(&pr)) {
        send_status_reply(-22);
        return;
    }

    const struct flat_binder_object *fbo_resp = NULL;
    const struct flat_binder_object *fbo_ind = NULL;
    for (size_t i = 0; i < pr.num_offsets; i++) {
        if (pr.offsets[i] + sizeof(struct flat_binder_object) <= pr.data_size) {
            const struct flat_binder_object *fbo =
                (const struct flat_binder_object *)(pr.data + pr.offsets[i]);
            if (i == 0) fbo_resp = fbo;
            else if (i == 1) fbo_ind = fbo;
        }
    }

    uint32_t new_resp_h = (fbo_resp && fbo_resp->hdr.type == BINDER_TYPE_HANDLE) ? fbo_resp->handle : 0;
    uint32_t new_ind_h = (fbo_ind && fbo_ind->hdr.type == BINDER_TYPE_HANDLE) ? fbo_ind->handle : 0;
    if (new_resp_h) binder_acquire_handle(new_resp_h);
    if (new_ind_h) binder_acquire_handle(new_ind_h);

    pthread_mutex_lock(&slot->lock);
    uint32_t old_resp_h = slot->fw_resp_handle;
    uint32_t old_ind_h = slot->fw_ind_handle;
    slot->fw_resp_handle = new_resp_h;
    slot->fw_ind_handle = new_ind_h;
    slot->cached_iccid[0] = '\0';
    slot->deferred_cs_cnt = 0;
    slot->iccid_query_inflight = false;
    slot->iccid_query_gen++;
    slot->snoop_iccid_valid = false;
    slot->has_ims_calls = false;
    slot->last_call_was_ims = false;
    slot->ims_call_mask = 0;
    memset(slot->ims_pending, 0, sizeof(slot->ims_pending));
    pthread_mutex_unlock(&slot->lock);

    if (old_resp_h) binder_release_handle(old_resp_h);
    if (old_ind_h) binder_release_handle(old_ind_h);

    /* Forward synchronous setResponseFunctions to vendor rild with our 1.1 proxies */
    uint8_t req_data[64 + sizeof(struct flat_binder_object) * 2];
    size_t pos = 0;
    size_t tok_len = strlen(TOK_RADIO_1_0) + 1;
    size_t tok_pad = ALIGN4(tok_len);
    memset(req_data, 0, sizeof(req_data));
    memcpy(req_data, TOK_RADIO_1_0, tok_len);
    pos += tok_pad;

    binder_size_t req_offs[2];
    req_offs[0] = pos;
    struct flat_binder_object *out0 = (struct flat_binder_object *)(req_data + pos);
    out0->hdr.type = BINDER_TYPE_BINDER;
    out0->flags = 0x7fU | FLAT_BINDER_FLAG_ACCEPTS_FDS;
    out0->binder = (binder_uintptr_t)(new_resp_h ? slot->resp_proxy : NULL);
    out0->cookie = (binder_uintptr_t)(new_resp_h ? slot->resp_proxy : NULL);
    pos += sizeof(*out0);

    req_offs[1] = pos;
    struct flat_binder_object *out1 = (struct flat_binder_object *)(req_data + pos);
    out1->hdr.type = BINDER_TYPE_BINDER;
    out1->flags = 0x7fU | FLAT_BINDER_FLAG_ACCEPTS_FDS;
    out1->binder = (binder_uintptr_t)(new_ind_h ? slot->ind_proxy : NULL);
    out1->cookie = (binder_uintptr_t)(new_ind_h ? slot->ind_proxy : NULL);
    pos += sizeof(*out1);

    struct binder_transaction_data v_reply;
    bool got_reply = false;
    int rc = binder_transact_sg(slot->vendor_radio_handle, TX_RADIO_SET_RESPONSE_FUNCTIONS,
                                TF_ACCEPT_FDS, req_data, pos, req_offs, sizeof(req_offs),
                                0, &v_reply, &got_reply);
    if (rc == -2) {
        ALOGE("Vendor rild died during setResponseFunctions slot=%d; exiting", slot->slot_idx);
        send_status_reply(-32);
        exit(1);
    }
    if (rc != 0 || !got_reply) {
        send_status_reply(-22);
        return;
    }

    ALOGI("setResponseFunctions slot%d complete (resp=%u, ind=%u)",
          slot->slot_idx + 1, new_resp_h, new_ind_h);
    register_ims_response_functions(slot, new_resp_h != 0 || new_ind_h != 0);
    send_simple_reply((const void *)(uintptr_t)v_reply.data.ptr.buffer, v_reply.data_size,
                      (const binder_size_t *)(uintptr_t)v_reply.data.ptr.offsets,
                      v_reply.offsets_size);
    binder_free_buffer(v_reply.data.ptr.buffer);
}

static void handle_radio_v12_v14(RadioSlot *slot, const struct binder_transaction_data *tr) {
    HidlParcelReader pr;
    pr_init(&pr, tr);
    int32_t serial = 0;
    if (!pr_skip_iface_token(&pr) || !pr_read_i32(&pr, &serial)) {
        ALOGW("slot%d malformed request code=%u", slot->slot_idx + 1, tr->code);
        return;
    }

    switch (tr->code) {
        case TX_RADIO_START_NETWORK_SCAN_1_2:
            send_simple_resp_error(slot, TOK_RADIO_RESP_1_1, TX_RESP_START_NETWORK_SCAN_1_1,
                                   serial, RADIO_ERR_REQUEST_NOT_SUPPORTED);
            return;

        case TX_RADIO_SET_INDICATION_FILTER_1_2: {
            int32_t filter = 0;
            if (!pr_read_i32(&pr, &filter)) filter = 0x7;
            HidlParcelBuilder pb;
            pb_init(&pb);
            pb_write_iface_token(&pb, TOK_RADIO_1_0);
            pb_write_i32(&pb, serial);
            pb_write_i32(&pb, filter & 0x7);
            send_pb_to_vendor(slot, TX_RADIO_SET_INDICATION_FILTER, &pb);
            pb_free(&pb);
            return;
        }

        case TX_RADIO_SET_SIGNAL_STRENGTH_CRITERIA:
            send_simple_resp_error(slot, TOK_RADIO_RESP_1_2,
                                   TX_RESP_SET_SIGNAL_STRENGTH_CRITERIA_1_2,
                                   serial, RADIO_ERR_NONE);
            return;

        case TX_RADIO_SET_LINK_CAP_CRITERIA:
            send_simple_resp_error(slot, TOK_RADIO_RESP_1_2,
                                   TX_RESP_SET_LINK_CAP_CRITERIA_1_2,
                                   serial, RADIO_ERR_NONE);
            return;

        case TX_RADIO_SETUP_DATA_CALL_1_2:
            send_simple_resp_error(slot, TOK_RADIO_RESP_1_4, TX_RESP_SETUP_DATA_CALL_1_4,
                                   serial, RADIO_ERR_REQUEST_NOT_SUPPORTED);
            return;

        case TX_RADIO_DEACTIVATE_DATA_CALL_1_2: {
            int32_t cid = 0, reason = 1;
            pr_read_i32(&pr, &cid);
            pr_read_i32(&pr, &reason);
            HidlParcelBuilder pb;
            pb_init(&pb);
            pb_write_iface_token(&pb, TOK_RADIO_1_0);
            pb_write_i32(&pb, serial);
            pb_write_i32(&pb, cid);
            pb_write_bool(&pb, reason == 2);
            send_pb_to_vendor(slot, TX_RADIO_DEACTIVATE_DATA_CALL, &pb);
            pb_free(&pb);
            return;
        }

        case TX_RADIO_SET_SYS_SEL_CHANNELS:
            send_simple_resp_error(slot, TOK_RADIO_RESP_1_3, TX_RESP_SET_SYS_SEL_CHANNELS_1_3,
                                   serial, RADIO_ERR_REQUEST_NOT_SUPPORTED);
            return;

        case TX_RADIO_ENABLE_MODEM: {
            bool on = true;
            pr_read_bool(&pr, &on);
            pthread_mutex_lock(&slot->lock);
            slot->modem_enabled = on;
            pthread_mutex_unlock(&slot->lock);
            send_simple_resp_error(slot, TOK_RADIO_RESP_1_3, TX_RESP_ENABLE_MODEM_1_3,
                                   serial, RADIO_ERR_NONE);
            return;
        }

        case TX_RADIO_GET_MODEM_STACK_STATUS: {
            uint32_t fw_resp = get_fw_resp_handle(slot);
            if (!fw_resp) return;
            pthread_mutex_lock(&slot->lock);
            bool on = slot->modem_enabled;
            pthread_mutex_unlock(&slot->lock);
            HidlParcelBuilder pb;
            pb_init(&pb);
            pb_write_iface_token(&pb, TOK_RADIO_RESP_1_3);
            struct RadioResponseInfo *info = (struct RadioResponseInfo *)pb_alloc(&pb, sizeof(*info));
            if (info) {
                info->type = 0;
                info->serial = serial;
                info->error = RADIO_ERR_NONE;
                pb_add_root_buf(&pb, info, sizeof(*info));
            }
            pb_write_bool(&pb, on);
            send_pb_oneway(fw_resp, TX_RESP_GET_MODEM_STACK_STATUS_1_3, &pb);
            pb_free(&pb);
            return;
        }

        case TX_RADIO_SETUP_DATA_CALL_1_4: {
            int32_t access_nw = 0;
            pr_read_i32(&pr, &access_nw);
            size_t dp_obj_idx = 0;
            const struct binder_buffer_object *dp_bbo =
                pr_read_root_buf(&pr, sizeof(struct V14_DataProfileInfo), &dp_obj_idx);
            bool roaming_allowed = false;
            pr_read_bool(&pr, &roaming_allowed);
            if (!dp_bbo || !dp_bbo->buffer) {
                send_simple_resp_error(slot, TOK_RADIO_RESP_1_4, TX_RESP_SETUP_DATA_CALL_1_4,
                                       serial, RADIO_ERR_INVALID_ARGUMENTS);
                return;
            }
            HidlParcelBuilder pb;
            pb_init(&pb);
            pb_write_iface_token(&pb, TOK_RADIO_1_0);
            pb_write_i32(&pb, serial);
            pb_write_i32(&pb, access_network_to_radio_tech(access_nw));
            struct V10_DataProfileInfo *dp10 =
                (struct V10_DataProfileInfo *)pb_alloc(&pb, sizeof(*dp10));
            ssize_t out_dp_idx = pb_add_root_buf(&pb, dp10, sizeof(*dp10));
            if (dp10 && out_dp_idx >= 0) {
                convert_dp14_to_dp10(&pb, out_dp_idx, &pr, dp_obj_idx,
                                     (const uint8_t *)(uintptr_t)dp_bbo->buffer, 0, dp10, 0);
            }
            pb_write_bool(&pb, false); /* modemCognitive */
            pb_write_bool(&pb, roaming_allowed);
            pb_write_bool(&pb, false); /* isRoaming */
            send_pb_to_vendor(slot, TX_RADIO_SETUP_DATA_CALL, &pb);
            pb_free(&pb);
            return;
        }

        case TX_RADIO_SET_INITIAL_ATTACH_APN_1_4: {
            size_t dp_obj_idx = 0;
            const struct binder_buffer_object *dp_bbo =
                pr_read_root_buf(&pr, sizeof(struct V14_DataProfileInfo), &dp_obj_idx);
            if (!dp_bbo || !dp_bbo->buffer) return;
            HidlParcelBuilder pb;
            pb_init(&pb);
            pb_write_iface_token(&pb, TOK_RADIO_1_0);
            pb_write_i32(&pb, serial);
            struct V10_DataProfileInfo *dp10 =
                (struct V10_DataProfileInfo *)pb_alloc(&pb, sizeof(*dp10));
            ssize_t out_dp_idx = pb_add_root_buf(&pb, dp10, sizeof(*dp10));
            if (dp10 && out_dp_idx >= 0) {
                convert_dp14_to_dp10(&pb, out_dp_idx, &pr, dp_obj_idx,
                                     (const uint8_t *)(uintptr_t)dp_bbo->buffer, 0, dp10, 0);
            }
            pb_write_bool(&pb, false); /* modemCognitive */
            pb_write_bool(&pb, false); /* isRoaming */
            send_pb_to_vendor(slot, TX_RADIO_SET_INITIAL_ATTACH_APN, &pb);
            pb_free(&pb);
            return;
        }

        case TX_RADIO_SET_DATA_PROFILE_1_4: {
            size_t vec_hdr_idx = 0;
            const struct binder_buffer_object *vh_bbo =
                pr_read_root_buf(&pr, sizeof(struct hidl_vec_wire), &vec_hdr_idx);
            if (!vh_bbo || !vh_bbo->buffer) return;
            uint32_t cnt = 0;
            size_t in_elems_idx = (size_t)-1;
            const uint8_t *in_elems = pr_read_child_vec(&pr, vec_hdr_idx,
                                                        (const uint8_t *)(uintptr_t)vh_bbo->buffer,
                                                        0, 0, sizeof(struct V14_DataProfileInfo),
                                                        &cnt, &in_elems_idx);

            HidlParcelBuilder pb;
            pb_init(&pb);
            pb_write_iface_token(&pb, TOK_RADIO_1_0);
            pb_write_i32(&pb, serial);

            struct hidl_vec_wire *out_vh = (struct hidl_vec_wire *)pb_alloc(&pb, sizeof(*out_vh));
            ssize_t out_vh_idx = pb_add_root_buf(&pb, out_vh, sizeof(*out_vh));
            void *out_elems = NULL;
            ssize_t out_elems_idx = pb_emit_vec_field(&pb, out_vh_idx, out_vh, 0,
                                                      in_elems ? cnt : 0,
                                                      sizeof(struct V10_DataProfileInfo), &out_elems);
            for (uint32_t i = 0; in_elems && out_elems && i < cnt; i++) {
                struct V10_DataProfileInfo *dp10 =
                    (struct V10_DataProfileInfo *)((uint8_t *)out_elems + i * sizeof(*dp10));
                convert_dp14_to_dp10(&pb, out_elems_idx, &pr, in_elems_idx,
                                     in_elems, i * sizeof(struct V14_DataProfileInfo),
                                     dp10, i * sizeof(*dp10));
            }
            pb_write_bool(&pb, false); /* isRoaming */
            send_pb_to_vendor(slot, TX_RADIO_SET_DATA_PROFILE, &pb);
            pb_free(&pb);
            return;
        }

        case TX_RADIO_EMERGENCY_DIAL_1_4: {
            size_t dial_idx = 0;
            const struct binder_buffer_object *dial_bbo =
                pr_read_root_buf(&pr, sizeof(struct V10_Dial), &dial_idx);
            if (!dial_bbo || !dial_bbo->buffer) {
                send_simple_resp_error(slot, TOK_RADIO_RESP_1_4, TX_RESP_EMERGENCY_DIAL_1_4,
                                       serial, RADIO_ERR_INVALID_ARGUMENTS);
                return;
            }
            record_emerg_serial(slot, serial);
            const struct V10_Dial *in_dial = (const struct V10_Dial *)(uintptr_t)dial_bbo->buffer;

            HidlParcelBuilder pb;
            pb_init(&pb);
            pb_write_iface_token(&pb, TOK_RADIO_1_0);
            pb_write_i32(&pb, serial);
            struct V10_Dial *out_dial = (struct V10_Dial *)pb_alloc(&pb, sizeof(*out_dial));
            ssize_t out_dial_idx = pb_add_root_buf(&pb, out_dial, sizeof(*out_dial));
            if (out_dial && out_dial_idx >= 0) {
                out_dial->clir = in_dial->clir;
                pb_emit_string(&pb, out_dial_idx, out_dial, offsetof(struct V10_Dial, address),
                               pr_read_child_str(&pr, dial_idx, offsetof(struct V10_Dial, address), 0));
                uint32_t ucnt = 0;
                size_t in_u_idx = (size_t)-1;
                const uint8_t *in_u = pr_read_child_vec(&pr, dial_idx, (const uint8_t *)in_dial,
                                                        offsetof(struct V10_Dial, uusInfo), 0,
                                                        sizeof(struct V10_UusInfo), &ucnt, &in_u_idx);
                void *out_u = NULL;
                ssize_t out_u_idx = pb_emit_vec_field(&pb, out_dial_idx, out_dial,
                                                      offsetof(struct V10_Dial, uusInfo),
                                                      in_u ? ucnt : 0, sizeof(struct V10_UusInfo), &out_u);
                for (uint32_t i = 0; in_u && out_u && i < ucnt; i++) {
                    const struct V10_UusInfo *su = (const struct V10_UusInfo *)(in_u + i * sizeof(*su));
                    struct V10_UusInfo *du = (struct V10_UusInfo *)((uint8_t *)out_u + i * sizeof(*du));
                    du->uusType = su->uusType;
                    du->uusDcs = su->uusDcs;
                    pb_emit_string(&pb, out_u_idx, out_u,
                                   i * sizeof(*du) + offsetof(struct V10_UusInfo, uusData),
                                   pr_read_child_str(&pr, in_u_idx, offsetof(struct V10_UusInfo, uusData),
                                                     i * sizeof(*su)));
                }
            }
            send_pb_to_vendor(slot, TX_RADIO_DIAL, &pb);
            pb_free(&pb);
            return;
        }

        case TX_RADIO_START_NETWORK_SCAN_1_4:
            send_simple_resp_error(slot, TOK_RADIO_RESP_1_4, TX_RESP_START_NETWORK_SCAN_1_4,
                                   serial, RADIO_ERR_REQUEST_NOT_SUPPORTED);
            return;

        case TX_RADIO_GET_PREF_NW_TYPE_BITMAP: {
            HidlParcelBuilder pb;
            pb_init(&pb);
            pb_write_iface_token(&pb, TOK_RADIO_1_0);
            pb_write_i32(&pb, serial);
            send_pb_to_vendor(slot, TX_RADIO_GET_PREF_NW_TYPE, &pb);
            pb_free(&pb);
            return;
        }

        case TX_RADIO_SET_PREF_NW_TYPE_BITMAP: {
            int32_t raf = 0;
            pr_read_i32(&pr, &raf);
            HidlParcelBuilder pb;
            pb_init(&pb);
            pb_write_iface_token(&pb, TOK_RADIO_1_0);
            pb_write_i32(&pb, serial);
            pb_write_i32(&pb, raf_bitmap_to_nt(raf));
            send_pb_to_vendor(slot, TX_RADIO_SET_PREF_NW_TYPE, &pb);
            pb_free(&pb);
            return;
        }

        case TX_RADIO_SET_ALLOWED_CARRIERS_1_4:
            send_simple_resp_error(slot, TOK_RADIO_RESP_1_4, TX_RESP_SET_ALLOWED_CARRIERS_1_4,
                                   serial, RADIO_ERR_REQUEST_NOT_SUPPORTED);
            return;

        case TX_RADIO_GET_ALLOWED_CARRIERS_1_4: {
            uint32_t fw_resp = get_fw_resp_handle(slot);
            if (!fw_resp) return;
            HidlParcelBuilder pb;
            pb_init(&pb);
            pb_write_iface_token(&pb, TOK_RADIO_RESP_1_4);
            struct RadioResponseInfo *info = (struct RadioResponseInfo *)pb_alloc(&pb, sizeof(*info));
            if (info) {
                info->type = 0;
                info->serial = serial;
                info->error = RADIO_ERR_NONE;
                pb_add_root_buf(&pb, info, sizeof(*info));
            }
            struct V14_CarrierRestrictionsWithPriority *cr =
                (struct V14_CarrierRestrictionsWithPriority *)pb_alloc(&pb, sizeof(*cr));
            ssize_t cr_idx = pb_add_root_buf(&pb, cr, sizeof(*cr));
            if (cr && cr_idx >= 0) {
                cr->allowedCarriersPrioritized = 1;
                pb_emit_vec_field(&pb, cr_idx, cr,
                                  offsetof(struct V14_CarrierRestrictionsWithPriority, allowedCarriers),
                                  0, 1, NULL);
                pb_emit_vec_field(&pb, cr_idx, cr,
                                  offsetof(struct V14_CarrierRestrictionsWithPriority, excludedCarriers),
                                  0, 1, NULL);
            }
            pb_write_i32(&pb, 0); /* SimLockMultiSimPolicy::NO_MULTISIM_POLICY */
            send_pb_oneway(fw_resp, TX_RESP_GET_ALLOWED_CARRIERS_1_4, &pb);
            pb_free(&pb);
            return;
        }

        case TX_RADIO_GET_SIGNAL_STRENGTH_1_4: {
            HidlParcelBuilder pb;
            pb_init(&pb);
            pb_write_iface_token(&pb, TOK_RADIO_1_0);
            pb_write_i32(&pb, serial);
            send_pb_to_vendor(slot, TX_RADIO_GET_SIGNAL_STRENGTH, &pb);
            pb_free(&pb);
            return;
        }

        default:
            ALOGW("slot%d unhandled extended IRadio code=%u serial=%d",
                  slot->slot_idx + 1, tr->code, serial);
            return;
    }
}

/* ---- IRadioResponse / IRadioIndication Translators (rild -> Bridge -> Framework) ---- */

static void send_converted_cell_info_list(HidlParcelBuilder *pb,
                                          const HidlParcelReader *pr,
                                          size_t in_vh_idx, const uint8_t *in_vh_buf) {
    uint32_t in_cnt = 0;
    size_t in_elems_idx = (size_t)-1;
    const uint8_t *in_elems = pr_read_child_vec(pr, in_vh_idx, in_vh_buf, 0, 0,
                                                sizeof(struct V10_CellInfo), &in_cnt, &in_elems_idx);

    uint32_t out_cnt = 0;
    if (in_elems && in_cnt > 0) {
        for (uint32_t i = 0; i < in_cnt; i++) {
            const struct V10_CellInfo *c =
                (const struct V10_CellInfo *)(in_elems + i * sizeof(*c));
            if (c->cellInfoType >= 1 && c->cellInfoType <= 5) out_cnt++;
        }
    }

    struct hidl_vec_wire *out_vh = (struct hidl_vec_wire *)pb_alloc(pb, sizeof(*out_vh));
    ssize_t out_vh_idx = pb_add_root_buf(pb, out_vh, sizeof(*out_vh));
    void *out_elems = NULL;
    ssize_t out_elems_idx = pb_emit_vec_field(pb, out_vh_idx, out_vh, 0,
                                              out_cnt, sizeof(struct V14_CellInfo), &out_elems);
    if (out_cnt == 0 || !out_elems || out_elems_idx < 0) return;

    uint32_t w = 0;
    for (uint32_t i = 0; i < in_cnt && w < out_cnt; i++) {
        size_t in_off = i * sizeof(struct V10_CellInfo);
        const struct V10_CellInfo *src = (const struct V10_CellInfo *)(in_elems + in_off);
        if (src->cellInfoType < 1 || src->cellInfoType > 5) continue;

        size_t out_off = w * sizeof(struct V14_CellInfo);
        struct V14_CellInfo *dst = (struct V14_CellInfo *)((uint8_t *)out_elems + out_off);
        memset(dst, 0, sizeof(*dst));
        dst->isRegistered = src->registered ? 1U : 0U;
        dst->connectionStatus = src->registered ? 1 : 0; /* PRIMARY_SERVING : NONE */

        size_t union_off = out_off + offsetof(struct V14_CellInfo, info) +
                           offsetof(struct V14_CellInfoUnion, u);

        uint32_t sub_cnt = 0;
        size_t sub_idx = (size_t)-1;
        if (src->cellInfoType == 1) { /* GSM -> hidl_d = 0 */
            dst->info.hidl_d = 0;
            const uint8_t *sv = pr_read_child_vec(pr, in_elems_idx, in_elems,
                                                  offsetof(struct V10_CellInfo, gsm),
                                                  in_off, sizeof(struct V10_CellInfoGsm),
                                                  &sub_cnt, &sub_idx);
            if (sv && sub_cnt > 0) {
                const struct V10_CellInfoGsm *sg = (const struct V10_CellInfoGsm *)sv;
                dst->info.u.gsm.signalStrengthGsm = sg->signalStrengthGsm;
                convert_ci_gsm_10_to_12(pb, out_elems_idx, out_elems,
                                        union_off + offsetof(struct V12_CellInfoGsm, cellIdentityGsm),
                                        pr, sub_idx, sv, 0);
            } else {
                pb_emit_string(pb, out_elems_idx, out_elems, union_off + 0, "");
                pb_emit_string(pb, out_elems_idx, out_elems, union_off + 16, "");
                pb_emit_string(pb, out_elems_idx, out_elems, union_off + 48, "");
                pb_emit_string(pb, out_elems_idx, out_elems, union_off + 64, "");
            }
        } else if (src->cellInfoType == 2) { /* CDMA -> hidl_d = 1 */
            dst->info.hidl_d = 1;
            const uint8_t *sv = pr_read_child_vec(pr, in_elems_idx, in_elems,
                                                  offsetof(struct V10_CellInfo, cdma),
                                                  in_off, sizeof(struct V10_CellInfoCdma),
                                                  &sub_cnt, &sub_idx);
            if (sv && sub_cnt > 0) {
                const struct V10_CellInfoCdma *sc = (const struct V10_CellInfoCdma *)sv;
                dst->info.u.cdma.signalStrengthCdma = sc->signalStrengthCdma;
                dst->info.u.cdma.signalStrengthEvdo = sc->signalStrengthEvdo;
                convert_ci_cdma_10_to_12(pb, out_elems_idx, out_elems,
                                         union_off + offsetof(struct V12_CellInfoCdma, cellIdentityCdma),
                                         sv, 0);
            } else {
                pb_emit_string(pb, out_elems_idx, out_elems, union_off + 24, "");
                pb_emit_string(pb, out_elems_idx, out_elems, union_off + 40, "");
            }
        } else if (src->cellInfoType == 3) { /* LTE -> hidl_d = 4 */
            dst->info.hidl_d = 4;
            const uint8_t *sv = pr_read_child_vec(pr, in_elems_idx, in_elems,
                                                  offsetof(struct V10_CellInfo, lte),
                                                  in_off, sizeof(struct V10_CellInfoLte),
                                                  &sub_cnt, &sub_idx);
            if (sv && sub_cnt > 0) {
                const struct V10_CellInfoLte *sl = (const struct V10_CellInfoLte *)sv;
                dst->info.u.lte.signalStrengthLte = sl->signalStrengthLte;
                dst->info.u.lte.isEndcAvailable = 0;
                convert_ci_lte_10_to_12(pb, out_elems_idx, out_elems,
                                        union_off + offsetof(struct V14_CellInfoLte, cellIdentityLte),
                                        pr, sub_idx, sv, 0);
            } else {
                dst->info.u.lte.cellIdentityLte.bandwidth = INT32_MAX_VAL;
                pb_emit_string(pb, out_elems_idx, out_elems, union_off + 0, "");
                pb_emit_string(pb, out_elems_idx, out_elems, union_off + 16, "");
                pb_emit_string(pb, out_elems_idx, out_elems, union_off + 48, "");
                pb_emit_string(pb, out_elems_idx, out_elems, union_off + 64, "");
            }
        } else if (src->cellInfoType == 4) { /* WCDMA -> hidl_d = 2 */
            dst->info.hidl_d = 2;
            const uint8_t *sv = pr_read_child_vec(pr, in_elems_idx, in_elems,
                                                  offsetof(struct V10_CellInfo, wcdma),
                                                  in_off, sizeof(struct V10_CellInfoWcdma),
                                                  &sub_cnt, &sub_idx);
            if (sv && sub_cnt > 0) {
                const struct V10_CellInfoWcdma *sw = (const struct V10_CellInfoWcdma *)sv;
                dst->info.u.wcdma.signalStrengthWcdma.base = sw->signalStrengthWcdma;
                dst->info.u.wcdma.signalStrengthWcdma.rscp = 255;
                dst->info.u.wcdma.signalStrengthWcdma.ecno = 255;
                convert_ci_wcdma_10_to_12(pb, out_elems_idx, out_elems,
                                          union_off + offsetof(struct V12_CellInfoWcdma, cellIdentityWcdma),
                                          pr, sub_idx, sv, 0);
            } else {
                pb_emit_string(pb, out_elems_idx, out_elems, union_off + 0, "");
                pb_emit_string(pb, out_elems_idx, out_elems, union_off + 16, "");
                pb_emit_string(pb, out_elems_idx, out_elems, union_off + 48, "");
                pb_emit_string(pb, out_elems_idx, out_elems, union_off + 64, "");
            }
        } else if (src->cellInfoType == 5) { /* TD_SCDMA -> hidl_d = 3 */
            dst->info.hidl_d = 3;
            const uint8_t *sv = pr_read_child_vec(pr, in_elems_idx, in_elems,
                                                  offsetof(struct V10_CellInfo, tdscdma),
                                                  in_off, sizeof(struct V10_CellInfoTdscdma),
                                                  &sub_cnt, &sub_idx);
            if (sv && sub_cnt > 0) {
                const struct V10_CellInfoTdscdma *st = (const struct V10_CellInfoTdscdma *)sv;
                dst->info.u.tdscdma.signalStrengthTdscdma.signalStrength = 99;
                dst->info.u.tdscdma.signalStrengthTdscdma.bitErrorRate = 99;
                dst->info.u.tdscdma.signalStrengthTdscdma.rscp =
                    (st->signalStrengthTdscdma.rscp > 0 && st->signalStrengthTdscdma.rscp != INT32_MAX_VAL)
                        ? st->signalStrengthTdscdma.rscp
                        : 255;
                convert_ci_tds_10_to_12(pb, out_elems_idx, out_elems,
                                        union_off + offsetof(struct V12_CellInfoTdscdma, cellIdentityTdscdma),
                                        pr, sub_idx, sv, 0);
            } else {
                dst->info.u.tdscdma.cellIdentityTdscdma.uarfcn = INT32_MAX_VAL;
                pb_emit_string(pb, out_elems_idx, out_elems, union_off + 0, "");
                pb_emit_string(pb, out_elems_idx, out_elems, union_off + 16, "");
                pb_emit_string(pb, out_elems_idx, out_elems, union_off + 56, "");
                pb_emit_string(pb, out_elems_idx, out_elems, union_off + 72, "");
            }
        }
        w++;
    }
}

static void send_converted_data_call_list(HidlParcelBuilder *pb,
                                          const HidlParcelReader *pr,
                                          size_t in_vh_idx, const uint8_t *in_vh_buf) {
    uint32_t cnt = 0;
    size_t in_elems_idx = (size_t)-1;
    const uint8_t *in_elems = pr_read_child_vec(pr, in_vh_idx, in_vh_buf, 0, 0,
                                                sizeof(struct V10_SetupDataCallResult),
                                                &cnt, &in_elems_idx);

    struct hidl_vec_wire *out_vh = (struct hidl_vec_wire *)pb_alloc(pb, sizeof(*out_vh));
    ssize_t out_vh_idx = pb_add_root_buf(pb, out_vh, sizeof(*out_vh));
    void *out_elems = NULL;
    ssize_t out_elems_idx = pb_emit_vec_field(pb, out_vh_idx, out_vh, 0,
                                              in_elems ? cnt : 0,
                                              sizeof(struct V14_SetupDataCallResult), &out_elems);
    for (uint32_t i = 0; in_elems && out_elems && i < cnt; i++) {
        convert_sdc10_to_sdc14(pb, out_elems_idx, out_elems,
                               i * sizeof(struct V14_SetupDataCallResult),
                               pr, in_elems_idx, in_elems,
                               i * sizeof(struct V10_SetupDataCallResult));
    }
}

static void handle_vendor_response(RadioSlot *slot, const struct binder_transaction_data *tr) {
    uint32_t fw_resp = get_fw_resp_handle(slot);
    if (fw_resp == 0) return;

    HidlParcelReader pr;
    pr_init(&pr, tr);
    if (!pr_skip_iface_token(&pr)) return;

    size_t info_idx = 0;
    const struct binder_buffer_object *info_bbo =
        pr_read_root_buf(&pr, sizeof(struct RadioResponseInfo), &info_idx);
    if (!info_bbo || !info_bbo->buffer) return;
    const struct RadioResponseInfo *in_info =
        (const struct RadioResponseInfo *)(uintptr_t)info_bbo->buffer;

    HidlParcelBuilder pb;
    pb_init(&pb);
    uint32_t out_code = tr->code;

    switch (tr->code) {
        case TX_RESP_GET_ICC_CARD_STATUS: {
            size_t cs_idx = 0;
            const struct binder_buffer_object *cs_bbo =
                pr_read_root_buf(&pr, sizeof(struct V10_CardStatus), &cs_idx);
            if (!cs_bbo || !cs_bbo->buffer) goto bail_pb;

            const struct V10_CardStatus *in_cs =
                (const struct V10_CardStatus *)(uintptr_t)cs_bbo->buffer;
            DeferredCardStatus dcs;
            memset(&dcs, 0, sizeof(dcs));
            dcs.info = *in_info;
            dcs.cs = *in_cs;

            uint32_t acnt = 0;
            size_t in_apps_idx = (size_t)-1;
            const uint8_t *in_apps = pr_read_child_vec(&pr, cs_idx, (const uint8_t *)in_cs,
                                                       offsetof(struct V10_CardStatus, applications),
                                                       0, sizeof(struct V10_AppStatus),
                                                       &acnt, &in_apps_idx);
            if (!in_apps) acnt = 0;
            if (acnt > MAX_CARD_APPS) acnt = MAX_CARD_APPS;
            dcs.app_cnt = acnt;
            for (uint32_t i = 0; i < acnt; i++) {
                size_t aoff = i * sizeof(struct V10_AppStatus);
                const struct V10_AppStatus *sa = (const struct V10_AppStatus *)(in_apps + aoff);
                dcs.apps[i].app = *sa;
                safe_copy_str(dcs.apps[i].aid, sizeof(dcs.apps[i].aid),
                              pr_read_child_str(&pr, in_apps_idx,
                                                offsetof(struct V10_AppStatus, aidPtr), aoff));
                safe_copy_str(dcs.apps[i].label, sizeof(dcs.apps[i].label),
                              pr_read_child_str(&pr, in_apps_idx,
                                                offsetof(struct V10_AppStatus, appLabelPtr), aoff));
            }

            if (in_info->error != RADIO_ERR_NONE || dcs.cs.cardState != 1) {
                pthread_mutex_lock(&slot->lock);
                slot->cached_iccid[0] = '\0';
                pthread_mutex_unlock(&slot->lock);
                pb_free(&pb);
                emit_card_status_1_4(slot, &dcs, "");
                return;
            }

            char local_iccid[32];
            char query_aid[64];
            local_iccid[0] = '\0';
            query_aid[0] = '\0';
            bool start_query = false;
            bool emit_now = false;
            int32_t qserial = 0;
            uint32_t qgen = 0;

            pthread_mutex_lock(&slot->lock);
            if (slot->cached_iccid[0] != '\0') {
                safe_copy_str(local_iccid, sizeof(local_iccid), slot->cached_iccid);
                emit_now = true;
            } else if (slot->deferred_cs_cnt >= MAX_DEFERRED_CS) {
                emit_now = true;
            } else {
                slot->deferred_cs[slot->deferred_cs_cnt++] = dcs;
                if (!slot->iccid_query_inflight) {
                    slot->iccid_query_inflight = true;
                    slot->iccid_query_gen++;
                    qgen = slot->iccid_query_gen;
                    qserial = (int32_t)(BRIDGE_ICCID_SERIAL_BASE +
                                        (slot->slot_idx << 8) +
                                        (int32_t)(qgen & 0xFFU));
                    slot->iccid_query_serial = qserial;
                    int32_t gidx = dcs.cs.gsmUmtsSubscriptionAppIndex;
                    if (gidx >= 0 && (uint32_t)gidx < dcs.app_cnt) {
                        safe_copy_str(query_aid, sizeof(query_aid), dcs.apps[gidx].aid);
                    } else if (dcs.app_cnt > 0) {
                        safe_copy_str(query_aid, sizeof(query_aid), dcs.apps[0].aid);
                    }
                    start_query = true;
                }
            }
            pthread_mutex_unlock(&slot->lock);

            pb_free(&pb);
            if (emit_now) {
                emit_card_status_1_4(slot, &dcs, local_iccid);
                return;
            }
            if (start_query) {
                IccidTimeoutArg *ta = (IccidTimeoutArg *)malloc(sizeof(*ta));
                if (ta) {
                    ta->slot = slot;
                    ta->gen = qgen;
                    bionic_pthread_t tid = 0;
                    if (pthread_create(&tid, NULL, iccid_timeout_thread, ta) == 0) {
                        pthread_detach(tid);
                    } else {
                        free(ta);
                    }
                }
                send_internal_read_iccid(slot, qserial, query_aid);
            }
            return;
        }

        case TX_RESP_ICC_IO_FOR_APP: {
            pthread_mutex_lock(&slot->lock);
            bool is_internal = (slot->iccid_query_inflight &&
                                in_info->serial == slot->iccid_query_serial);
            bool is_snoop = (!is_internal && slot->snoop_iccid_valid &&
                             in_info->serial == slot->snoop_iccid_serial);
            if (is_snoop) slot->snoop_iccid_valid = false;
            pthread_mutex_unlock(&slot->lock);

            if (!is_internal && !is_snoop) {
                pb_free(&pb);
                goto passthrough;
            }

            size_t res_idx = 0;
            const struct binder_buffer_object *res_bbo =
                pr_read_root_buf(&pr, sizeof(struct V10_IccIoResult), &res_idx);
            const struct V10_IccIoResult *res =
                (res_bbo && res_bbo->buffer)
                    ? (const struct V10_IccIoResult *)(uintptr_t)res_bbo->buffer
                    : NULL;
            const char *sim_resp =
                res ? pr_read_child_str(&pr, res_idx,
                                        offsetof(struct V10_IccIoResult, simResponse), 0)
                    : NULL;

            char decoded[32];
            bool ok = (in_info->error == RADIO_ERR_NONE && res &&
                       res->sw1 == 0x90 && res->sw2 == 0x00 && sim_resp &&
                       decode_iccid_bcd(sim_resp, decoded, sizeof(decoded)));

            if (is_internal) {
                if (ok) {
                    pthread_mutex_lock(&slot->lock);
                    safe_copy_str(slot->cached_iccid, sizeof(slot->cached_iccid), decoded);
                    pthread_mutex_unlock(&slot->lock);
                    ALOGI("slot%d cached EF_ICCID (len=%zu)", slot->slot_idx + 1, strlen(decoded));
                } else {
                    ALOGW("slot%d internal EF_ICCID read failed (err=%d sw1=0x%x sw2=0x%x)",
                          slot->slot_idx + 1, in_info->error,
                          res ? res->sw1 : -1, res ? res->sw2 : -1);
                }
                pb_free(&pb);
                flush_deferred_card_statuses(slot);
                return;
            }

            if (ok) {
                bool need_notify = false;
                pthread_mutex_lock(&slot->lock);
                if (slot->cached_iccid[0] == '\0') {
                    safe_copy_str(slot->cached_iccid, sizeof(slot->cached_iccid), decoded);
                    need_notify = true;
                }
                pthread_mutex_unlock(&slot->lock);
                if (need_notify) {
                    ALOGI("slot%d snooped EF_ICCID (len=%zu); notifying simStatusChanged",
                          slot->slot_idx + 1, strlen(decoded));
                    send_synthetic_sim_status_changed(slot);
                }
            }
            pb_free(&pb);
            goto passthrough;
        }

        case TX_RESP_GET_CURRENT_CALLS: {
            size_t vh_idx = 0;
            const struct binder_buffer_object *vh_bbo =
                pr_read_root_buf(&pr, sizeof(struct hidl_vec_wire), &vh_idx);
            if (!vh_bbo || !vh_bbo->buffer) goto bail_pb;

            uint32_t ccnt = 0;
            size_t in_c_idx = (size_t)-1;
            const uint8_t *in_c = pr_read_child_vec(&pr, vh_idx, (const uint8_t *)(uintptr_t)vh_bbo->buffer,
                                                    0, 0, sizeof(struct V10_Call), &ccnt, &in_c_idx);
            if (!in_c) ccnt = 0;

            if (ccnt == 0 && in_info->error == RADIO_ERR_NONE &&
                get_vendor_ims_handle(slot) != 0) {
                int32_t bserial = ims_pending_alloc(slot, in_info->serial,
                                                    TX_RESP_GET_CURRENT_CALLS_1_2);
                if (bserial != 0) {
                    struct RadioResponseInfo acked_info = *in_info;
                    if (in_info->type == 2) {
                        send_radio_response_ack(slot);
                        acked_info.type = 0;
                    }
                    pb_free(&pb);
                    HidlParcelBuilder ipb;
                    pb_init(&ipb);
                    pb_write_iface_token(&ipb, TOK_HW_RADIO_IMS_1_0);
                    pb_write_i32(&ipb, bserial);
                    int rc = send_pb_to_vendor_ims(slot, TX_IMS_GET_CURRENT_IMS_CALLS, &ipb);
                    pb_free(&ipb);
                    if (rc == 0) return;
                    ims_pending_cancel(slot, bserial);
                    emit_empty_current_calls_1_2(slot, &acked_info);
                    return;
                }
            }

            if (ccnt > 0) {
                pthread_mutex_lock(&slot->lock);
                slot->has_ims_calls = false;
                slot->last_call_was_ims = false;
                slot->ims_call_mask = 0;
                pthread_mutex_unlock(&slot->lock);
            }

            out_code = TX_RESP_GET_CURRENT_CALLS_1_2;
            pb_write_iface_token(&pb, TOK_RADIO_RESP_1_2);
            struct RadioResponseInfo *oi = (struct RadioResponseInfo *)pb_alloc(&pb, sizeof(*oi));
            if (oi) { *oi = *in_info; pb_add_root_buf(&pb, oi, sizeof(*oi)); }

            struct hidl_vec_wire *out_vh = (struct hidl_vec_wire *)pb_alloc(&pb, sizeof(*out_vh));
            ssize_t out_vh_idx = pb_add_root_buf(&pb, out_vh, sizeof(*out_vh));
            void *out_c = NULL;
            ssize_t out_c_idx = pb_emit_vec_field(&pb, out_vh_idx, out_vh, 0,
                                                  ccnt, sizeof(struct V12_Call), &out_c);
            for (uint32_t i = 0; in_c && out_c && i < ccnt; i++) {
                size_t ioff = i * sizeof(struct V10_Call);
                size_t ooff = i * sizeof(struct V12_Call);
                const struct V10_Call *sc = (const struct V10_Call *)(in_c + ioff);
                struct V12_Call *dc = (struct V12_Call *)((uint8_t *)out_c + ooff);
                dc->base = *sc;
                dc->audioQuality = 0;
                pb_emit_string(&pb, out_c_idx, out_c, ooff + offsetof(struct V10_Call, number),
                               pr_read_child_str(&pr, in_c_idx, offsetof(struct V10_Call, number), ioff));
                pb_emit_string(&pb, out_c_idx, out_c, ooff + offsetof(struct V10_Call, name),
                               pr_read_child_str(&pr, in_c_idx, offsetof(struct V10_Call, name), ioff));

                uint32_t ucnt = 0;
                size_t in_u_idx = (size_t)-1;
                const uint8_t *in_u = pr_read_child_vec(&pr, in_c_idx, in_c,
                                                        offsetof(struct V10_Call, uusInfo), ioff,
                                                        sizeof(struct V10_UusInfo), &ucnt, &in_u_idx);
                void *out_u = NULL;
                ssize_t out_u_idx = pb_emit_vec_field(&pb, out_c_idx, out_c,
                                                      ooff + offsetof(struct V10_Call, uusInfo),
                                                      in_u ? ucnt : 0, sizeof(struct V10_UusInfo), &out_u);
                for (uint32_t j = 0; in_u && out_u && j < ucnt; j++) {
                    size_t uoff = j * sizeof(struct V10_UusInfo);
                    const struct V10_UusInfo *su = (const struct V10_UusInfo *)(in_u + uoff);
                    struct V10_UusInfo *du = (struct V10_UusInfo *)((uint8_t *)out_u + uoff);
                    *du = *su;
                    pb_emit_string(&pb, out_u_idx, out_u, uoff + offsetof(struct V10_UusInfo, uusData),
                                   pr_read_child_str(&pr, in_u_idx, offsetof(struct V10_UusInfo, uusData), uoff));
                }
            }
            break;
        }

        case TX_RESP_DIAL: {
            if (!consume_emerg_serial(slot, in_info->serial)) {
                pb_free(&pb);
                goto passthrough;
            }
            out_code = TX_RESP_EMERGENCY_DIAL_1_4;
            pb_write_iface_token(&pb, TOK_RADIO_RESP_1_4);
            struct RadioResponseInfo *oi = (struct RadioResponseInfo *)pb_alloc(&pb, sizeof(*oi));
            if (oi) { *oi = *in_info; pb_add_root_buf(&pb, oi, sizeof(*oi)); }
            break;
        }

        case TX_RESP_GET_SIGNAL_STRENGTH: {
            size_t ss_idx = 0;
            const struct binder_buffer_object *ss_bbo =
                pr_read_root_buf(&pr, sizeof(struct V10_SignalStrength), &ss_idx);
            if (!ss_bbo || !ss_bbo->buffer) goto bail_pb;
            out_code = TX_RESP_GET_SIGNAL_STRENGTH_1_4;
            pb_write_iface_token(&pb, TOK_RADIO_RESP_1_4);
            struct RadioResponseInfo *oi = (struct RadioResponseInfo *)pb_alloc(&pb, sizeof(*oi));
            if (oi) { *oi = *in_info; pb_add_root_buf(&pb, oi, sizeof(*oi)); }
            struct V14_SignalStrength *ss14 =
                (struct V14_SignalStrength *)pb_alloc(&pb, sizeof(*ss14));
            if (ss14) {
                upgrade_signal_strength((const struct V10_SignalStrength *)(uintptr_t)ss_bbo->buffer, ss14);
                pb_add_root_buf(&pb, ss14, sizeof(*ss14));
            }
            break;
        }

        case TX_RESP_GET_VOICE_REG_STATE: {
            size_t v_idx = 0;
            const struct binder_buffer_object *v_bbo =
                pr_read_root_buf(&pr, sizeof(struct V10_VoiceRegStateResult), &v_idx);
            if (!v_bbo || !v_bbo->buffer) goto bail_pb;
            out_code = TX_RESP_GET_VOICE_REG_STATE_1_2;
            pb_write_iface_token(&pb, TOK_RADIO_RESP_1_2);
            struct RadioResponseInfo *oi = (struct RadioResponseInfo *)pb_alloc(&pb, sizeof(*oi));
            if (oi) { *oi = *in_info; pb_add_root_buf(&pb, oi, sizeof(*oi)); }
            const struct V10_VoiceRegStateResult *src =
                (const struct V10_VoiceRegStateResult *)(uintptr_t)v_bbo->buffer;
            struct V10_VoiceRegStateResult *dst =
                (struct V10_VoiceRegStateResult *)pb_alloc(&pb, sizeof(*dst));
            ssize_t dst_idx = pb_add_root_buf(&pb, dst, sizeof(*dst));
            if (dst && dst_idx >= 0) {
                *dst = *src;
                convert_cell_identity_union_10_to_12(
                    &pb, dst_idx, dst, offsetof(struct V10_VoiceRegStateResult, cellIdentity),
                    &pr, v_idx, (const uint8_t *)src, offsetof(struct V10_VoiceRegStateResult, cellIdentity));
            }
            break;
        }

        case TX_RESP_GET_DATA_REG_STATE: {
            size_t d_idx = 0;
            const struct binder_buffer_object *d_bbo =
                pr_read_root_buf(&pr, sizeof(struct V10_DataRegStateResult), &d_idx);
            if (!d_bbo || !d_bbo->buffer) goto bail_pb;
            out_code = TX_RESP_GET_DATA_REG_STATE_1_4;
            pb_write_iface_token(&pb, TOK_RADIO_RESP_1_4);
            struct RadioResponseInfo *oi = (struct RadioResponseInfo *)pb_alloc(&pb, sizeof(*oi));
            if (oi) { *oi = *in_info; pb_add_root_buf(&pb, oi, sizeof(*oi)); }
            const struct V10_DataRegStateResult *src =
                (const struct V10_DataRegStateResult *)(uintptr_t)d_bbo->buffer;
            struct V14_DataRegStateResult *dst =
                (struct V14_DataRegStateResult *)pb_alloc(&pb, sizeof(*dst));
            ssize_t dst_idx = pb_add_root_buf(&pb, dst, sizeof(*dst));
            if (dst && dst_idx >= 0) {
                memset(dst, 0, sizeof(*dst));
                dst->base = *src;
                convert_cell_identity_union_10_to_12(
                    &pb, dst_idx, dst, offsetof(struct V14_DataRegStateResult, base.cellIdentity),
                    &pr, d_idx, (const uint8_t *)src, offsetof(struct V10_DataRegStateResult, cellIdentity));
            }
            break;
        }

        case TX_RESP_SETUP_DATA_CALL: {
            size_t dc_idx = 0;
            const struct binder_buffer_object *dc_bbo =
                pr_read_root_buf(&pr, sizeof(struct V10_SetupDataCallResult), &dc_idx);
            if (!dc_bbo || !dc_bbo->buffer) goto bail_pb;
            out_code = TX_RESP_SETUP_DATA_CALL_1_4;
            pb_write_iface_token(&pb, TOK_RADIO_RESP_1_4);
            struct RadioResponseInfo *oi = (struct RadioResponseInfo *)pb_alloc(&pb, sizeof(*oi));
            if (oi) { *oi = *in_info; pb_add_root_buf(&pb, oi, sizeof(*oi)); }
            struct V14_SetupDataCallResult *out_dc =
                (struct V14_SetupDataCallResult *)pb_alloc(&pb, sizeof(*out_dc));
            ssize_t out_dc_idx = pb_add_root_buf(&pb, out_dc, sizeof(*out_dc));
            if (out_dc && out_dc_idx >= 0) {
                convert_sdc10_to_sdc14(&pb, out_dc_idx, out_dc, 0, &pr, dc_idx,
                                       (const uint8_t *)(uintptr_t)dc_bbo->buffer, 0);
            }
            break;
        }

        case TX_RESP_GET_DATA_CALL_LIST: {
            size_t vh_idx = 0;
            const struct binder_buffer_object *vh_bbo =
                pr_read_root_buf(&pr, sizeof(struct hidl_vec_wire), &vh_idx);
            if (!vh_bbo || !vh_bbo->buffer) goto bail_pb;
            out_code = TX_RESP_GET_DATA_CALL_LIST_1_4;
            pb_write_iface_token(&pb, TOK_RADIO_RESP_1_4);
            struct RadioResponseInfo *oi = (struct RadioResponseInfo *)pb_alloc(&pb, sizeof(*oi));
            if (oi) { *oi = *in_info; pb_add_root_buf(&pb, oi, sizeof(*oi)); }
            send_converted_data_call_list(&pb, &pr, vh_idx, (const uint8_t *)(uintptr_t)vh_bbo->buffer);
            break;
        }

        case TX_RESP_SET_PREF_NW_TYPE:
            out_code = TX_RESP_SET_PREF_NW_TYPE_BITMAP_1_4;
            pb_write_iface_token(&pb, TOK_RADIO_RESP_1_4);
            {
                struct RadioResponseInfo *oi = (struct RadioResponseInfo *)pb_alloc(&pb, sizeof(*oi));
                if (oi) { *oi = *in_info; pb_add_root_buf(&pb, oi, sizeof(*oi)); }
            }
            break;

        case TX_RESP_GET_PREF_NW_TYPE: {
            int32_t nt = 9;
            pr_read_i32(&pr, &nt);
            out_code = TX_RESP_GET_PREF_NW_TYPE_BITMAP_1_4;
            pb_write_iface_token(&pb, TOK_RADIO_RESP_1_4);
            struct RadioResponseInfo *oi = (struct RadioResponseInfo *)pb_alloc(&pb, sizeof(*oi));
            if (oi) { *oi = *in_info; pb_add_root_buf(&pb, oi, sizeof(*oi)); }
            pb_write_i32(&pb, nt_to_raf_bitmap(nt));
            break;
        }

        case TX_RESP_GET_CELL_INFO_LIST: {
            size_t vh_idx = 0;
            const struct binder_buffer_object *vh_bbo =
                pr_read_root_buf(&pr, sizeof(struct hidl_vec_wire), &vh_idx);
            if (!vh_bbo || !vh_bbo->buffer) goto bail_pb;
            out_code = TX_RESP_GET_CELL_INFO_LIST_1_4;
            pb_write_iface_token(&pb, TOK_RADIO_RESP_1_4);
            struct RadioResponseInfo *oi = (struct RadioResponseInfo *)pb_alloc(&pb, sizeof(*oi));
            if (oi) { *oi = *in_info; pb_add_root_buf(&pb, oi, sizeof(*oi)); }
            send_converted_cell_info_list(&pb, &pr, vh_idx, (const uint8_t *)(uintptr_t)vh_bbo->buffer);
            break;
        }

        case TX_RESP_GET_IMS_REG_STATE: {
            bool is_reg = false;
            int32_t rat_family = 0;
            if (!pr_read_bool(&pr, &is_reg) || !pr_read_i32(&pr, &rat_family)) goto bail_pb;
            int32_t out_rat = rat_family;
            /* Huawei rild returns 1=3GPP/GSM, 2=3GPP2/CDMA; AOSP expects 0=THREE_GPP, 1=THREE_GPP2 */
            if (rat_family == 1) out_rat = 0;
            else if (rat_family == 2) out_rat = 1;
            ALOGI("slot%d getImsRegistrationState isReg=%d ratFamily %d->%d",
                  slot->slot_idx + 1, is_reg ? 1 : 0, rat_family, out_rat);
            out_code = TX_RESP_GET_IMS_REG_STATE;
            pb_write_iface_token(&pb, TOK_RADIO_RESP_1_0);
            struct RadioResponseInfo *oi = (struct RadioResponseInfo *)pb_alloc(&pb, sizeof(*oi));
            if (oi) { *oi = *in_info; pb_add_root_buf(&pb, oi, sizeof(*oi)); }
            pb_write_bool(&pb, is_reg);
            pb_write_i32(&pb, out_rat);
            break;
        }

        case TX_RESP_SET_SIM_CARD_POWER:
            out_code = TX_RESP_SET_SIM_CARD_POWER_1_1;
            pb_write_iface_token(&pb, TOK_RADIO_RESP_1_1);
            {
                struct RadioResponseInfo *oi = (struct RadioResponseInfo *)pb_alloc(&pb, sizeof(*oi));
                if (oi) { *oi = *in_info; pb_add_root_buf(&pb, oi, sizeof(*oi)); }
            }
            break;

        default:
            pb_free(&pb);
            goto passthrough;
    }

    send_pb_oneway(fw_resp, out_code, &pb);
    pb_free(&pb);
    return;

bail_pb:
    pb_free(&pb);
    return;

passthrough: {
    size_t num_offs = tr->offsets_size / sizeof(binder_size_t);
    binder_size_t sg_sz = compute_sg_buffers_size(
        (const uint8_t *)(uintptr_t)tr->data.ptr.buffer,
        (const binder_size_t *)(uintptr_t)tr->data.ptr.offsets,
        num_offs);
    bool dummy = false;
    binder_transact_sg(fw_resp, tr->code, TF_ONE_WAY,
                       (const void *)(uintptr_t)tr->data.ptr.buffer, tr->data_size,
                       (const void *)(uintptr_t)tr->data.ptr.offsets, tr->offsets_size,
                       sg_sz, NULL, &dummy);
}
}

static void handle_vendor_indication(RadioSlot *slot, const struct binder_transaction_data *tr) {
    uint32_t fw_ind = get_fw_ind_handle(slot);
    if (fw_ind == 0) return;

    if (tr->code == TX_IND_SIM_STATUS_CHANGED) {
        pthread_mutex_lock(&slot->lock);
        slot->cached_iccid[0] = '\0';
        pthread_mutex_unlock(&slot->lock);
    }

    if (tr->code != TX_IND_CURRENT_SIGNAL_STRENGTH &&
        tr->code != TX_IND_DATA_CALL_LIST_CHANGED &&
        tr->code != TX_IND_CELL_INFO_LIST) {
        size_t num_offs = tr->offsets_size / sizeof(binder_size_t);
        binder_size_t sg_sz = compute_sg_buffers_size(
            (const uint8_t *)(uintptr_t)tr->data.ptr.buffer,
            (const binder_size_t *)(uintptr_t)tr->data.ptr.offsets,
            num_offs);
        bool dummy = false;
        binder_transact_sg(fw_ind, tr->code, TF_ONE_WAY,
                           (const void *)(uintptr_t)tr->data.ptr.buffer, tr->data_size,
                           (const void *)(uintptr_t)tr->data.ptr.offsets, tr->offsets_size,
                           sg_sz, NULL, &dummy);
        return;
    }

    HidlParcelReader pr;
    pr_init(&pr, tr);
    int32_t ind_type = 0;
    if (!pr_skip_iface_token(&pr) || !pr_read_i32(&pr, &ind_type)) return;

    HidlParcelBuilder pb;
    pb_init(&pb);
    uint32_t out_code = tr->code;

    if (tr->code == TX_IND_CURRENT_SIGNAL_STRENGTH) {
        size_t ss_idx = 0;
        const struct binder_buffer_object *ss_bbo =
            pr_read_root_buf(&pr, sizeof(struct V10_SignalStrength), &ss_idx);
        if (!ss_bbo || !ss_bbo->buffer) { pb_free(&pb); return; }
        out_code = TX_IND_CURRENT_SIGNAL_STRENGTH_1_4;
        pb_write_iface_token(&pb, TOK_RADIO_IND_1_4);
        pb_write_i32(&pb, ind_type);
        struct V14_SignalStrength *ss14 =
            (struct V14_SignalStrength *)pb_alloc(&pb, sizeof(*ss14));
        if (ss14) {
            upgrade_signal_strength((const struct V10_SignalStrength *)(uintptr_t)ss_bbo->buffer, ss14);
            pb_add_root_buf(&pb, ss14, sizeof(*ss14));
        }
    } else if (tr->code == TX_IND_DATA_CALL_LIST_CHANGED) {
        size_t vh_idx = 0;
        const struct binder_buffer_object *vh_bbo =
            pr_read_root_buf(&pr, sizeof(struct hidl_vec_wire), &vh_idx);
        if (!vh_bbo || !vh_bbo->buffer) { pb_free(&pb); return; }
        out_code = TX_IND_DATA_CALL_LIST_CHANGED_1_4;
        pb_write_iface_token(&pb, TOK_RADIO_IND_1_4);
        pb_write_i32(&pb, ind_type);
        send_converted_data_call_list(&pb, &pr, vh_idx, (const uint8_t *)(uintptr_t)vh_bbo->buffer);
    } else if (tr->code == TX_IND_CELL_INFO_LIST) {
        size_t vh_idx = 0;
        const struct binder_buffer_object *vh_bbo =
            pr_read_root_buf(&pr, sizeof(struct hidl_vec_wire), &vh_idx);
        if (!vh_bbo || !vh_bbo->buffer) { pb_free(&pb); return; }
        out_code = TX_IND_CELL_INFO_LIST_1_4;
        pb_write_iface_token(&pb, TOK_RADIO_IND_1_4);
        pb_write_i32(&pb, ind_type);
        send_converted_cell_info_list(&pb, &pr, vh_idx, (const uint8_t *)(uintptr_t)vh_bbo->buffer);
    }

    send_pb_oneway(fw_ind, out_code, &pb);
    pb_free(&pb);
}

/* ---- Main Incoming Transaction Dispatcher ---- */

static void handle_transaction(const struct binder_transaction_data *tr) {
    bool is_oneway = (tr->flags & TF_ONE_WAY) != 0;
    ProxyObj *p = proxy_lookup_addref((uintptr_t)tr->target.ptr);
    if (!p) {
        collect_and_close_fds((const uint8_t *)(uintptr_t)tr->data.ptr.buffer,
                              tr->data_size,
                              (const binder_size_t *)(uintptr_t)tr->data.ptr.offsets,
                              tr->offsets_size / sizeof(binder_size_t));
        if (!is_oneway) send_status_reply(-32);
        binder_free_buffer(tr->data.ptr.buffer);
        return;
    }

    if (tr->code == TX_BASE_PING || tr->code == TX_BASE_INTERFACE_CHAIN ||
        tr->code == TX_BASE_INTERFACE_DESCRIPTOR || tr->code == TX_BASE_GET_HASH_CHAIN) {
        handle_ibase_direct(p, tr->code);
        binder_free_buffer(tr->data.ptr.buffer);
        proxy_dropref(p);
        return;
    }

    RadioSlot *slot = p->slot;
    if (p->kind == KIND_RADIO_SLOT) {
        if (tr->code == TX_RADIO_SET_RESPONSE_FUNCTIONS) {
            handle_set_response_functions(slot, tr);
        } else if (tr->code == TX_RADIO_SEND_IMS_SMS && try_remap_send_ims_sms(slot, tr)) {
            /* handled with remapped RadioTechnologyFamily */
        } else if (tr->code <= 136 && try_route_ims_call_control(slot, tr)) {
            /* routed to vendor IRadioIms */
        } else if (tr->code <= 136) {
            if (tr->code == TX_RADIO_ICC_IO_FOR_APP) {
                HidlParcelReader rpr;
                pr_init(&rpr, tr);
                int32_t fserial = 0;
                if (pr_skip_iface_token(&rpr) && pr_read_i32(&rpr, &fserial)) {
                    const struct binder_buffer_object *io_bbo =
                        pr_read_root_buf(&rpr, sizeof(struct V10_IccIo), NULL);
                    if (io_bbo && io_bbo->buffer) {
                        const struct V10_IccIo *io =
                            (const struct V10_IccIo *)(uintptr_t)io_bbo->buffer;
                        if (io->command == 0xB0 && io->fileId == 0x2FE2) {
                            pthread_mutex_lock(&slot->lock);
                            slot->snoop_iccid_serial = fserial;
                            slot->snoop_iccid_valid = true;
                            pthread_mutex_unlock(&slot->lock);
                        }
                    }
                }
            }
            /* 1.0/1.1 calls already carry exact token & payload */
            size_t num_offs = tr->offsets_size / sizeof(binder_size_t);
            binder_size_t sg_sz = compute_sg_buffers_size(
                (const uint8_t *)(uintptr_t)tr->data.ptr.buffer,
                (const binder_size_t *)(uintptr_t)tr->data.ptr.offsets,
                num_offs);
            bool dummy = false;
            int rc = binder_transact_sg(slot->vendor_radio_handle, tr->code,
                                        is_oneway ? TF_ONE_WAY : TF_ACCEPT_FDS,
                                        (const void *)(uintptr_t)tr->data.ptr.buffer,
                                        tr->data_size,
                                        (const void *)(uintptr_t)tr->data.ptr.offsets,
                                        tr->offsets_size, sg_sz, NULL, &dummy);
            if (rc == -2) {
                ALOGE("Vendor rild died (BR_DEAD_REPLY slot%d code=%u); exiting for init restart",
                      slot->slot_idx + 1, tr->code);
                if (!is_oneway) send_status_reply(-32);
                exit(1);
            }
            if (!is_oneway && rc != 0) send_status_reply(-22);
        } else {
            handle_radio_v12_v14(slot, tr);
        }
    } else if (p->kind == KIND_RADIO_RESPONSE) {
        handle_vendor_response(slot, tr);
    } else if (p->kind == KIND_RADIO_INDICATION) {
        handle_vendor_indication(slot, tr);
    } else if (p->kind == KIND_IMS_RESPONSE) {
        handle_vendor_ims_response(slot, tr);
    } else if (p->kind == KIND_IMS_INDICATION) {
        handle_vendor_ims_indication(slot, tr);
    }

    collect_and_close_fds((const uint8_t *)(uintptr_t)tr->data.ptr.buffer,
                          tr->data_size,
                          (const binder_size_t *)(uintptr_t)tr->data.ptr.offsets,
                          tr->offsets_size / sizeof(binder_size_t));
    binder_free_buffer(tr->data.ptr.buffer);
    proxy_dropref(p);
}

/* ---- Thread Pool & Binder Looper ---- */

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

/* ---- hwservicemanager Client Calls ---- */

static int sm_get(const char *fq_name, const char *inst_name, uint32_t *handle_out) {
    struct hidl_string_wire fq_hdr = {(uint64_t)(uintptr_t)fq_name, (uint32_t)strlen(fq_name), 0};
    struct hidl_string_wire in_hdr = {(uint64_t)(uintptr_t)inst_name, (uint32_t)strlen(inst_name), 0};

    uint8_t data[64 + sizeof(struct binder_buffer_object) * 4];
    size_t raw_tok = strlen(SM_TOKEN) + 1;
    size_t pos = ALIGN4(raw_tok);
    memset(data, 0, sizeof(data));
    memcpy(data, SM_TOKEN, raw_tok);

    binder_size_t offs[4];
    for (size_t i = 0; i < 4; i++) offs[i] = pos + i * sizeof(struct binder_buffer_object);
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

    uint8_t data[64 + sizeof(struct binder_buffer_object) * 2 + sizeof(struct flat_binder_object)];
    size_t raw_tok = strlen(SM_TOKEN) + 1;
    size_t pos = ALIGN4(raw_tok);
    memset(data, 0, sizeof(data));
    memcpy(data, SM_TOKEN, raw_tok);

    binder_size_t offs[3];
    offs[0] = pos;
    offs[1] = pos + sizeof(struct binder_buffer_object);
    offs[2] = pos + sizeof(struct binder_buffer_object) * 2;

    fill_ptr_obj((struct binder_buffer_object *)(data + offs[0]), 0,
                 &in_hdr, sizeof(in_hdr), 0, 0);
    fill_ptr_obj((struct binder_buffer_object *)(data + offs[1]), BINDER_BUFFER_FLAG_HAS_PARENT,
                 inst_name, strlen(inst_name) + 1, 0, 0);

    struct flat_binder_object *fbo = (struct flat_binder_object *)(data + offs[2]);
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

static bool init_and_register_slot(int idx, const char *inst_name) {
    RadioSlot *s = &g_slots[idx];
    if (s->radio_proxy) return true;

    uint32_t vh = 0;
    if (sm_get("android.hardware.radio@1.1::IRadio", inst_name, &vh) != 0) {
        return false;
    }

    s->slot_idx = idx;
    s->inst_name = inst_name;
    s->vendor_radio_handle = vh;
    s->modem_enabled = true;
    pthread_mutex_init(&s->lock, NULL);

    s->radio_proxy = proxy_create(KIND_RADIO_SLOT, idx, s);
    s->resp_proxy = proxy_create(KIND_RADIO_RESPONSE, idx, s);
    s->ind_proxy = proxy_create(KIND_RADIO_INDICATION, idx, s);
    s->ims_resp_proxy = proxy_create(KIND_IMS_RESPONSE, idx, s);
    s->ims_ind_proxy = proxy_create(KIND_IMS_INDICATION, idx, s);
    if (!s->radio_proxy || !s->resp_proxy || !s->ind_proxy ||
        !s->ims_resp_proxy || !s->ims_ind_proxy) return false;

    bind_vendor_ims_if_needed(s);

    if (sm_add(inst_name, s->radio_proxy) != 0) {
        ALOGE("failed to register android.hardware.radio@1.4::IRadio/%s", inst_name);
        return false;
    }
    ALOGI("bound vendor @1.1::IRadio/%s (handle=%u) -> registered @1.4::IRadio/%s",
          inst_name, vh, inst_name);
    return true;
}

static void *slot2_bg_waiter(void *arg) {
    (void)arg;
    for (int i = 0; i < 240; i++) {
        if (init_and_register_slot(1, "slot2")) break;
        usleep(250000);
    }
    return NULL;
}

int main(int argc, char **argv, char **envp) {
    (void)argc;
    (void)argv;
    (void)envp;

    pthread_mutex_init(&g_proxy_lock, NULL);
    memset(g_slots, 0, sizeof(g_slots));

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

    /* Spawn worker pool before hwservicemanager transactions */
    for (int i = 0; i < INITIAL_WORKERS; i++) {
        maybe_spawn_worker(false);
    }

    /* Poll up to 60s for slot1 & slot2; after 15s proceed with slot1 and watch slot2 in bg */
    bool s1_ok = false;
    bool s2_ok = false;
    for (int i = 0; i < 300; i++) {
        if (!s1_ok) s1_ok = init_and_register_slot(0, "slot1");
        if (!s2_ok) s2_ok = init_and_register_slot(1, "slot2");
        if (s1_ok && s2_ok) break;
        if (s1_ok && i >= 75) {
            ALOGW("slot2 not ready yet after 15s; continuing with slot1 and watching slot2 in bg");
            bionic_pthread_t tid = 0;
            if (pthread_create(&tid, NULL, slot2_bg_waiter, NULL) == 0) pthread_detach(tid);
            break;
        }
        usleep(200000);
    }
    if (!s1_ok) {
        ALOGE("timed out waiting for android.hardware.radio@1.1::IRadio/slot1");
        return 1;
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
