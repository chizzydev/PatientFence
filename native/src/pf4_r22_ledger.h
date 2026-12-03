#ifndef PF4_R22_LEDGER_H
#define PF4_R22_LEDGER_H

#include "pf4_r21_ledger.h"
#include <stdint.h>

#define PF4_R22_EVENT_REPLAY               8u
#define PF4_R22_EVENT_IDEMPOTENCY_CONFLICT 9u

#define PF4_R22_FLAG_REPLAY_BEGIN         UINT32_C(0x00000002)
#define PF4_R22_FLAG_REPLAY_COMMIT        UINT32_C(0x00000004)
#define PF4_R22_FLAG_CONFLICT_PATIENT     UINT32_C(0x00000008)
#define PF4_R22_FLAG_CONFLICT_SESSION     UINT32_C(0x00000010)
#define PF4_R22_FLAG_CONFLICT_PAYLOAD     UINT32_C(0x00000020)
#define PF4_R22_FLAG_CONFLICT_ACQUISITION UINT32_C(0x00000040)
#define PF4_R22_CONFLICT_MASK (PF4_R22_FLAG_CONFLICT_PATIENT | PF4_R22_FLAG_CONFLICT_SESSION | PF4_R22_FLAG_CONFLICT_PAYLOAD | PF4_R22_FLAG_CONFLICT_ACQUISITION)

#define PF4_R22_SENSOR_GENERIC_NUMERIC 1u
#define PF4_R22_UNIT_ARBITRARY_MILLI   1u

typedef struct {
    uint64_t captured_monotonic_ns;
    int64_t value_milli;
    uint32_t sensor_kind;
    uint32_t unit_code;
    uint32_t quality_flags;
    uint32_t reserved;
} pf4_r22_measurement_t;

typedef struct {
    pf4_r21_summary_t clinical;
    uint64_t replays;
    uint64_t conflicts;
    uint64_t idempotent_requests;
} pf4_r22_summary_t;

typedef struct {
    uint64_t acquisition_id;
    uint64_t request_id;
    uint64_t session_id;
    uint64_t payload_hash;
    uint64_t state_sequence;
    uint64_t audit_sequence;
    char patient[PF4_R21_PATIENT_MAX];
    uint32_t outcome;
    uint32_t flags;
    uint32_t replay_count;
    uint32_t conflict_count;
    pf4_r22_measurement_t measurement;
} pf4_r22_request_outcome_t;

uint64_t pf4_r22_measurement_hash(const pf4_r22_measurement_t *measurement);

int pf4_r22_ledger_append_begin(pf4_r21_ledger_t *ledger,
                                uint32_t current_epoch,
                                const char *patient,
                                uint64_t session_id,
                                uint64_t acquisition_id,
                                uint64_t request_id,
                                const pf4_r22_measurement_t *measurement,
                                uint32_t kernel_pid,
                                uint32_t kernel_type,
                                uint64_t *sequence);

int pf4_r22_ledger_append_replay(pf4_r21_ledger_t *ledger,
                                 uint32_t current_epoch,
                                 uint64_t request_id,
                                 uint64_t acquisition_id,
                                 uint64_t session_id,
                                 const char *patient,
                                 const pf4_r22_measurement_t *measurement,
                                 uint32_t replay_flag,
                                 uint32_t kernel_pid,
                                 uint32_t kernel_type,
                                 uint64_t *sequence);

int pf4_r22_ledger_append_conflict(pf4_r21_ledger_t *ledger,
                                   uint32_t current_epoch,
                                   uint64_t request_id,
                                   uint64_t attempted_acquisition_id,
                                   uint64_t attempted_session_id,
                                   const char *attempted_patient,
                                   const pf4_r22_measurement_t *attempted_measurement,
                                   uint32_t conflict_flags,
                                   uint32_t kernel_pid,
                                   uint32_t kernel_type,
                                   uint64_t *sequence);

int pf4_r22_ledger_lookup_request(pf4_r21_ledger_t *ledger,
                                  uint64_t request_id,
                                  pf4_r22_request_outcome_t *outcome);

int pf4_r22_ledger_summary(pf4_r21_ledger_t *ledger,
                           pf4_r22_summary_t *summary);

#endif
