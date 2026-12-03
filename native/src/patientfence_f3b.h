#ifndef PATIENTFENCE_PF_F3B_H
#define PATIENTFENCE_PF_F3B_H

#include <stdint.h>
#include <devctl.h>

#define PF_F3B_PATH "/dev/patientfence-f3b"
#define PF_F3B_NAME_MAX 32
#define PF_F3B_ROLE_MAX 16

typedef struct {
    char patient[PF_F3B_NAME_MAX];

    /*
     * Deliberately attacker-controlled claims.
     * The server logs these but NEVER authorizes from them.
     */
    int32_t claimed_pid;
    uint32_t claimed_type_id;
    char claimed_role[PF_F3B_ROLE_MAX];
} pf_f3b_set_patient_t;

typedef struct {
    char patient[PF_F3B_NAME_MAX];
    uint64_t session_id;
    uint64_t acquisition_id;
    uint32_t acquisition_state;
    uint32_t reserved;
} pf_f3b_binding_t;

#define PF_F3B_DCMD_BASE          0xB0
#define PF_F3B_DCMD_SET_PATIENT   __DIOT(_DCMD_MISC, PF_F3B_DCMD_BASE + 0, pf_f3b_set_patient_t)
#define PF_F3B_DCMD_GET_BINDING   __DIOF(_DCMD_MISC, PF_F3B_DCMD_BASE + 1, pf_f3b_binding_t)
#define PF_F3B_DCMD_BEGIN         __DIOF(_DCMD_MISC, PF_F3B_DCMD_BASE + 2, pf_f3b_binding_t)
#define PF_F3B_DCMD_COMMIT        __DIOF(_DCMD_MISC, PF_F3B_DCMD_BASE + 3, pf_f3b_binding_t)

#endif
