#ifndef PATIENTFENCE_PF4_R22_H
#define PATIENTFENCE_PF4_R22_H

#include <stdint.h>
#include <devctl.h>
#include "patientfence_f3b.h"
#include "patientfence_pf4_r21.h"
#include "pf4_r22_ledger.h"

#define PF4_R22_DCMD_BEGIN_IDEMPOTENT  __DIOTF(_DCMD_MISC, PF_F3B_DCMD_BASE + 10, pf4_r22_transaction_t)
#define PF4_R22_DCMD_COMMIT_IDEMPOTENT __DIOTF(_DCMD_MISC, PF_F3B_DCMD_BASE + 11, pf4_r22_transaction_t)
#define PF4_R22_DCMD_REQUEST_LOOKUP    __DIOTF(_DCMD_MISC, PF_F3B_DCMD_BASE + 12, pf4_r22_request_outcome_t)
#define PF4_R22_DCMD_SUMMARY           __DIOF(_DCMD_MISC, PF_F3B_DCMD_BASE + 13, pf4_r22_summary_t)

typedef struct {
    uint64_t request_id;
    uint64_t acquisition_id;
    uint64_t expected_session_id;
    char patient[PF4_R21_PATIENT_MAX];
    pf4_r22_measurement_t measurement;

    uint64_t result_acquisition_id;
    uint64_t result_session_id;
    uint64_t payload_hash;
    uint64_t state_sequence;
    uint64_t audit_sequence;
    uint32_t outcome;
    uint32_t replayed;
    uint32_t replay_count;
    uint32_t conflict_count;
    uint32_t result_flags;
    uint32_t reserved;
} pf4_r22_transaction_t;

#endif
