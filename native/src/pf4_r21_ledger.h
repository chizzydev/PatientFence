#ifndef PF4_R21_LEDGER_H
#define PF4_R21_LEDGER_H

#include <stddef.h>
#include <stdint.h>

#define PF4_R21_LEDGER_PATH "/data/home/root/pf4_r21_clinical_ledger.bin"
#define PF4_R21_LEDGER_RECORD_SIZE 160u
#define PF4_R21_PATIENT_MAX 32u
#define PF4_R21_MAX_RECORDS 65536u
#define PF4_R21_MAX_ACQUISITIONS 32768u

#define PF4_R21_FLAG_LATE_PRESERVED UINT32_C(0x00000001)

#define PF4_R21_EVENT_GENESIS          1u
#define PF4_R21_EVENT_SERVER_START     2u
#define PF4_R21_EVENT_TRANSITION       3u
#define PF4_R21_EVENT_BEGIN            4u
#define PF4_R21_EVENT_COMMIT           5u
#define PF4_R21_EVENT_REACQUIRE        6u
#define PF4_R21_EVENT_REFUSED_STALE    7u

#define PF4_R21_OUTCOME_UNKNOWN             0u
#define PF4_R21_OUTCOME_IN_PROGRESS         1u
#define PF4_R21_OUTCOME_COMMITTED           2u
#define PF4_R21_OUTCOME_REACQUIRE_REQUIRED  3u

typedef struct pf4_r21_ledger pf4_r21_ledger_t;

typedef struct {
    uint64_t records;
    uint64_t server_starts;
    uint64_t transitions;
    uint64_t begins;
    uint64_t commits;
    uint64_t reacquire_required;
    uint64_t refused_stale;
    uint64_t late_preserved;
    uint64_t in_progress;
    uint64_t max_sequence;
    uint32_t current_epoch;
    uint32_t integrity_ok;
} pf4_r21_summary_t;

typedef struct {
    uint64_t acquisition_id;
    uint64_t request_id;
    uint64_t session_id;
    uint64_t last_sequence;
    char patient[PF4_R21_PATIENT_MAX];
    uint32_t outcome;
    uint32_t flags;
} pf4_r21_outcome_t;

int pf4_r21_ledger_provision(uint32_t genesis_epoch);
int pf4_r21_ledger_validate(pf4_r21_summary_t *summary);
int pf4_r21_ledger_open(pf4_r21_ledger_t **out);
int pf4_r21_ledger_bind_epoch(pf4_r21_ledger_t *ledger,
                              uint32_t current_epoch,
                              uint64_t *recovered_count,
                              uint64_t *last_sequence);
int pf4_r21_ledger_append_server_start(pf4_r21_ledger_t *ledger,
                                       uint32_t current_epoch,
                                       uint64_t *sequence);
int pf4_r21_ledger_append_transition(pf4_r21_ledger_t *ledger,
                                     uint32_t current_epoch,
                                     const char *patient,
                                     uint64_t session_id,
                                     uint32_t kernel_pid,
                                     uint32_t kernel_type,
                                     uint64_t *sequence);
int pf4_r21_ledger_append_begin(pf4_r21_ledger_t *ledger,
                                uint32_t current_epoch,
                                const char *patient,
                                uint64_t session_id,
                                uint64_t acquisition_id,
                                uint64_t request_id,
                                uint32_t kernel_pid,
                                uint32_t kernel_type,
                                uint64_t *sequence);
int pf4_r21_ledger_append_commit(pf4_r21_ledger_t *ledger,
                                 uint32_t current_epoch,
                                 uint64_t acquisition_id,
                                 uint32_t flags,
                                 uint32_t kernel_pid,
                                 uint32_t kernel_type,
                                 uint64_t *sequence);
int pf4_r21_ledger_append_refused_stale(pf4_r21_ledger_t *ledger,
                                        uint32_t current_epoch,
                                        const char *bound_patient,
                                        uint64_t bound_session,
                                        const char *current_patient,
                                        uint64_t current_session,
                                        uint32_t kernel_pid,
                                        uint32_t kernel_type,
                                        uint64_t *sequence);
int pf4_r21_ledger_summary(pf4_r21_ledger_t *ledger,
                           pf4_r21_summary_t *summary);
int pf4_r21_ledger_lookup(pf4_r21_ledger_t *ledger,
                          uint64_t acquisition_id,
                          pf4_r21_outcome_t *outcome);
int pf4_r21_ledger_assert_identity(pf4_r21_ledger_t *ledger);
void pf4_r21_ledger_close(pf4_r21_ledger_t *ledger);

#endif
