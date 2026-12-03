#ifndef PF5A_R3_PROTOCOL_H
#define PF5A_R3_PROTOCOL_H
#include <stdint.h>
#include <time.h>
#include <errno.h>
#include <devctl.h>
#include "patientfence_pf4_r22.h"
#define R3_CAPACITY 4096u
#define R3_TRACE_EVENT 0x3a5u
#define R3_QUERY __DIOTF(_DCMD_MISC, PF_F3B_DCMD_BASE+30, r3_record_t)
typedef struct {
    uint64_t trial;
    uint64_t t[8];
    uint64_t session, sequence;
    uint32_t mask, errors, trace_errors, data_active;
    uint32_t server_pid, receiver_tid, client_pid, client_tid;
    char patient[32];
} r3_record_t;
static inline int r3_clock(uint64_t *out) {
    int saved=errno;
    int rc=clock_gettime_ns(CLOCK_MONOTONIC,out);
    errno=saved;
    return rc;
}
#endif
