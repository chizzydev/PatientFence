/*
 * PatientFence PF-F4 R22 retry-safe durable clinical-truth derivative, preserving PF-F3B strict kernel security.
 * Before resource-manager attach, reserve a two-slot fsync-acknowledged boot epoch.
 * No journal? Corrupt journal? IO failure? Refuse server startup.
 * On-wire 64-bit IDs: [32-bit boot epoch][32-bit per-boot local counter].
 * R21 added a crash-consistent clinical decision ledger on the real resource-manager path.
 * R22 binds a stable client request ID to the actual measurement envelope and
 * provides deterministic durable replay/conflict semantics across lost ACKs.
 * Whole-system rollback and malicious recomputation remain outside this round.
 *
 * Original PF-F3B R1
 *
 * This server REQUIRES an active QNX security policy containing:
 *
 *   patientfence_server_t
 *   registrar_t
 *   meter_t
 *   class patientfence_control { set_patient };
 *
 * and a rule granting only registrar_t the custom set_patient permission
 * against patientfence_server_t.
 *
 * There is deliberately NO GID fallback in PF-F3B.
 */

/* QNX SDP 8.0 thread_pool_attr_t defaults THREAD_POOL_PARAM_T to
 * resmgr_context_t, whereas dispatch_block/unblock/handler and
 * dispatch_context_alloc/free use dispatch_context_t. Select the real
 * dispatch-layer context type BEFORE ANY QNX HEADER that may define the
 * thread-pool attribute. Do not cast function pointers: retain compiler
 * enforcement of callback ABI compatibility under -Werror.
 * QNX 8.0 Writing a Resource Manager: Multithreaded resource manager example.
 */
#define THREAD_POOL_PARAM_T dispatch_context_t

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <stdbool.h>
#include <pthread.h>
#include <inttypes.h>
#include <unistd.h>
#include <time.h>
#include <stdatomic.h>
#include <sched.h>
#include "pf4_r20_owner.h"
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/neutrino.h>

struct pf_f3b_ocb;
#define IOFUNC_OCB_T struct pf_f3b_ocb

#include <sys/iofunc.h>
#include <sys/dispatch.h>
#include <sys/resmgr.h>
#include <sys/iomsg.h>

#include <secpol/secpol.h>

#include "patientfence_f3b.h"
#include "patientfence_pf4_r22.h"
#include "pf4_r13_epoch.h"
#include "pf4_r22_ledger.h"
#include "r3_quiet.h"
#include "r4_protocol.h"
#include "r4_hook.h"
static _Atomic uint64_t r4_gate=R4_UNASSIGNED;
static _Thread_local uint64_t r4_dispatch_token,r4_entry_token;

#define PF_F3B_SECPOL_CLASS "patientfence_control"
#define PF_F3B_SECPOL_PERMISSION "set_patient"

struct pf_f3b_ocb {
    iofunc_ocb_t hdr;

    char bound_patient[PF_F3B_NAME_MAX];
    uint64_t bound_session;

    uint64_t acquisition_id;
    char acquisition_patient[PF_F3B_NAME_MAX];
    uint64_t acquisition_session;
    uint32_t acquisition_state;
    /* Control-only OCB metadata; no second patient/session authority. */
    pid_t control_pid;
    int control_tid;
    int control_consumed;
};

static pthread_mutex_t g_transition_mutex = PTHREAD_MUTEX_INITIALIZER;
static iofunc_attr_t g_attr;
static int pf_r2_start_control(void);
#ifdef PF5A_R2_EVIDENCE
static atomic_uint g_r2_data_entries;
static int g_r2_hold_data;
#endif
static iofunc_mount_t g_mount;
static iofunc_funcs_t g_mount_funcs;

static char g_current_patient[PF_F3B_NAME_MAX] = "NONE";
static uint64_t g_current_session = 0;
static uint32_t g_boot_epoch = 0;
static uint32_t g_local_session = 0;
static uint32_t g_next_local_acquisition = 5000;

static uint64_t pf_epoch_id(uint32_t local_id)
{
    return (((uint64_t)g_boot_epoch) << 32) | (uint64_t)local_id;
}


static secpol_permission_t *g_set_patient_perm = NULL;
static uint32_t g_server_type = 0;
static uint32_t g_registrar_type = SECPOL_INVALID_TYPE;
static uint32_t g_meter_type = SECPOL_INVALID_TYPE;
static pf4_r21_ledger_t *g_clinical_ledger = NULL;
#ifdef PF4_R22_EVIDENCE_FAULTS
static char g_r22_fail_after[16] = "";
static uint64_t g_r22_fail_request = 0u;
#endif

static void pf_copy_name(char dst[PF_F3B_NAME_MAX], const char *src)
{
    size_t n = strlen(src);

    if (n >= PF_F3B_NAME_MAX) {
        n = PF_F3B_NAME_MAX - 1;
    }

    memcpy(dst, src, n);
    dst[n] = '\0';
}

static IOFUNC_OCB_T *pf_ocb_calloc(resmgr_context_t *ctp, IOFUNC_ATTR_T *attr)
{
    struct pf_f3b_ocb *ocb;

    (void)attr;

    ocb = calloc(1, sizeof(*ocb));
    if (ocb == NULL) {
        errno = ENOMEM;
        return NULL;
    }

    if (pthread_mutex_lock(&g_transition_mutex) != 0) {
        free(ocb); errno = EBUSY; return NULL;
    }
    pf_copy_name(ocb->bound_patient, g_current_patient);
    ocb->bound_session = g_current_session;
    (void)pthread_mutex_unlock(&g_transition_mutex);

    printf("PF_F3B_OCB_ALLOC kernel_pid=%d kernel_type=%u patient=%s session=%llu\n",
           (int)ctp->info.pid,
           (unsigned)ctp->info.type_id,
           ocb->bound_patient,
           (unsigned long long)ocb->bound_session);
    fflush(stdout);

    return ocb;
}

static void pf_ocb_free(IOFUNC_OCB_T *base)
{
    struct pf_f3b_ocb *ocb = (struct pf_f3b_ocb *)base;

    printf("PF_F3B_OCB_FREE patient=%s session=%llu acquisition=%llu state=%u\n",
           ocb->bound_patient,
           (unsigned long long)ocb->bound_session,
           (unsigned long long)ocb->acquisition_id,
           (unsigned)ocb->acquisition_state);
    fflush(stdout);

    free(ocb);
}

static void pf_fill_binding(pf_f3b_binding_t *out,
                            const char *patient,
                            uint64_t session_id,
                            uint64_t acquisition_id,
                            uint32_t acquisition_state)
{
    memset(out, 0, sizeof(*out));
    pf_copy_name(out->patient, patient);
    out->session_id = session_id;
    out->acquisition_id = acquisition_id;
    out->acquisition_state = acquisition_state;
}

static int pf_init_policy(void)
{
    errno = 0;

    g_set_patient_perm = secpol_get_permission(NULL,
                                               PF_F3B_SECPOL_CLASS,
                                               PF_F3B_SECPOL_PERMISSION,
                                               SECPOL_PERM_STRICT);

    if (g_set_patient_perm == NULL) {
        fprintf(stderr,
                "PF_F3B_STRICT_PERMISSION=FAIL errno=%d\n",
                errno);
        return -1;
    }

    g_server_type = secpol_type_id();
    g_registrar_type = secpol_get_type_id(NULL, "registrar_t");
    g_meter_type = secpol_get_type_id(NULL, "meter_t");

    if (g_server_type == 0 ||
        g_server_type == SECPOL_INVALID_TYPE ||
        g_registrar_type == SECPOL_INVALID_TYPE ||
        g_meter_type == SECPOL_INVALID_TYPE) {
        fprintf(stderr,
                "PF_F3B_SERVER_TYPE=FAIL type=%u registrar_type=%u meter_type=%u\n",
                (unsigned)g_server_type, (unsigned)g_registrar_type,
                (unsigned)g_meter_type);
        return -1;
    }

    printf("PF_F3B_STRICT_PERMISSION=PASS class=%s permission=%s server_type=%u\n",
           PF_F3B_SECPOL_CLASS,
           PF_F3B_SECPOL_PERMISSION,
           (unsigned)g_server_type);
    fflush(stdout);

    return 0;
}


static int pf_r21_require_registrar(resmgr_context_t *ctp, const char *operation)
{
    if (ctp->info.type_id != g_registrar_type) {
        printf("PF4_R21_OPERATOR_DENIED operation=%s kernel_pid=%d kernel_type=%u\n",
               operation, (int)ctp->info.pid, (unsigned)ctp->info.type_id);
        fflush(stdout);
        return EPERM;
    }
    printf("PF4_R21_OPERATOR_ALLOWED operation=%s kernel_pid=%d kernel_type=%u\n",
           operation, (int)ctp->info.pid, (unsigned)ctp->info.type_id);
    fflush(stdout);
    return EOK;
}

static int pf_r22_require_meter(resmgr_context_t *ctp, const char *operation)
{
    if (ctp->info.type_id != g_meter_type) {
        printf("PF4_R22_METER_DENIED operation=%s kernel_pid=%d kernel_type=%u\n",
               operation, (int)ctp->info.pid, (unsigned)ctp->info.type_id);
        fflush(stdout);
        return EPERM;
    }
    return EOK;
}

static const char *pf_r22_outcome_name(uint32_t outcome)
{
    switch (outcome) {
    case PF4_R21_OUTCOME_IN_PROGRESS: return "IN_PROGRESS";
    case PF4_R21_OUTCOME_COMMITTED: return "COMMITTED";
    case PF4_R21_OUTCOME_REACQUIRE_REQUIRED: return "REACQUIRE_REQUIRED";
    default: return "UNKNOWN";
    }
}

static uint32_t pf_r22_conflict_flags(const pf4_r22_request_outcome_t *existing,
                                      const pf4_r22_transaction_t *requested,
                                      int include_acquisition)
{
    uint32_t flags = 0u;
    uint64_t hash;
    if (strcmp(existing->patient, requested->patient) != 0)
        flags |= PF4_R22_FLAG_CONFLICT_PATIENT;
    if (existing->session_id != requested->expected_session_id)
        flags |= PF4_R22_FLAG_CONFLICT_SESSION;
    hash = pf4_r22_measurement_hash(&requested->measurement);
    if (existing->payload_hash != hash ||
        memcmp(&existing->measurement, &requested->measurement,
               sizeof(requested->measurement)) != 0)
        flags |= PF4_R22_FLAG_CONFLICT_PAYLOAD;
    if (include_acquisition &&
        existing->acquisition_id != requested->acquisition_id)
        flags |= PF4_R22_FLAG_CONFLICT_ACQUISITION;
    return flags;
}

static void pf_r22_fill_tx(pf4_r22_transaction_t *out,
                           const pf4_r22_request_outcome_t *state,
                           uint32_t replayed)
{
    uint64_t request_id = out->request_id;
    pf4_r22_measurement_t measurement = out->measurement;
    char patient[PF4_R21_PATIENT_MAX];
    memcpy(patient, out->patient, sizeof(patient));
    memset(out, 0, sizeof(*out));
    out->request_id = request_id;
    out->acquisition_id = state->acquisition_id;
    out->expected_session_id = state->session_id;
    memcpy(out->patient, patient, sizeof(out->patient));
    out->measurement = measurement;
    out->result_acquisition_id = state->acquisition_id;
    out->result_session_id = state->session_id;
    out->payload_hash = state->payload_hash;
    out->state_sequence = state->state_sequence;
    out->audit_sequence = state->audit_sequence;
    out->outcome = state->outcome;
    out->replayed = replayed;
    out->replay_count = state->replay_count;
    out->conflict_count = state->conflict_count;
    out->result_flags = state->flags;
}

static void pf_r22_evidence_failpoint(const char *event, uint64_t request_id)
{
#ifdef PF4_R22_EVIDENCE_FAULTS
    if (g_r22_fail_request == request_id &&
        g_r22_fail_after[0] != '\0' &&
        strcmp(g_r22_fail_after, event) == 0) {
        printf("PF4_R22_EVIDENCE_CRASH=AFTER_%s_DURABLE request=%llu\n",
               event, (unsigned long long)request_id);
        fflush(stdout);
        _exit(strcmp(event, "COMMIT") == 0 ? 222 : 223);
    }
#else
    (void)event;
    (void)request_id;
#endif
}

static int pf_authorize_set_patient(resmgr_context_t *ctp,
                                    const pf_f3b_set_patient_t *requested)
{
    int rc;
    int saved_errno;

    printf("PF_F3B_IDENTITY op=SET_PATIENT kernel_pid=%d kernel_tid=%d "
           "kernel_scoid=%d kernel_type=%u claimed_pid=%d "
           "claimed_type=%u claimed_role=%s requested_patient=%s\n",
           (int)ctp->info.pid,
           (int)ctp->info.tid,
           (int)ctp->info.scoid,
           (unsigned)ctp->info.type_id,
           (int)requested->claimed_pid,
           (unsigned)requested->claimed_type_id,
           requested->claimed_role,
           requested->patient);
    fflush(stdout);

    errno = 0;

    rc = secpol_check_permission(&ctp->info,
                                 g_server_type,
                                 g_set_patient_perm);
    saved_errno = errno;

    if (rc != 0) {
        printf("PF_F3B_SET_PATIENT_DENIED kernel_pid=%d kernel_type=%u "
               "claimed_pid=%d claimed_type=%u claimed_role=%s errno=%d\n",
               (int)ctp->info.pid,
               (unsigned)ctp->info.type_id,
               (int)requested->claimed_pid,
               (unsigned)requested->claimed_type_id,
               requested->claimed_role,
               saved_errno);
        fflush(stdout);
        return EPERM;
    }

    printf("PF_F3B_SET_PATIENT_ALLOWED kernel_pid=%d kernel_type=%u "
           "claimed_pid=%d claimed_type=%u claimed_role=%s\n",
           (int)ctp->info.pid,
           (unsigned)ctp->info.type_id,
           (int)requested->claimed_pid,
           (unsigned)requested->claimed_type_id,
           requested->claimed_role);
    fflush(stdout);

    return EOK;
}

#include "r5_instrument.h"
#include "r5_audit.h"
#include "r4_gate.h"

static int pf_io_devctl_serialized(resmgr_context_t *ctp,
                        io_devctl_t *msg,
                        IOFUNC_OCB_T *base)
{
    struct pf_f3b_ocb *ocb = (struct pf_f3b_ocb *)base;
    io_devctl_t *reply_msg = (io_devctl_t *)ctp->msg;
    struct _io_devctl_reply *reply = &reply_msg->o;
    pf_f3b_binding_t *out =
        (pf_f3b_binding_t *)_IO_OUTPUT_PAYLOAD(reply_msg);
    size_t payload_size;
    size_t reply_capacity;
    size_t nbytes = 0;

    payload_size = ctp->size - sizeof(msg->i);

    if (ctp->info.dstmsglen < 0) {
        return EINVAL;
    }

    reply_capacity = (size_t)ctp->info.dstmsglen;

    if (msg->i.dcmd == R3_QUERY) return r3_query(ctp,msg);
    if (msg->i.dcmd == R4_STATUS) return r4_query(ctp,msg);
    if (msg->i.dcmd == PF4_R22_DCMD_SUMMARY) {
        pf4_r22_summary_t *summary_out =
            (pf4_r22_summary_t *)_IO_OUTPUT_PAYLOAD(reply_msg);
        int auth_rc = pf_r21_require_registrar(ctp, "R22_SUMMARY");
        if (auth_rc != EOK) return auth_rc;
        if (reply_capacity < (sizeof(*reply) + sizeof(*summary_out))) return EINVAL;
        if (pf4_r22_ledger_summary(g_clinical_ledger, summary_out) != 0) return EIO;
        nbytes = sizeof(*summary_out);
    } else if (msg->i.dcmd == PF4_R22_DCMD_REQUEST_LOOKUP) {
        pf4_r22_request_outcome_t requested;
        pf4_r22_request_outcome_t *lookup_out =
            (pf4_r22_request_outcome_t *)_IO_OUTPUT_PAYLOAD(reply_msg);
        int auth_rc = pf_r21_require_registrar(ctp, "R22_REQUEST_LOOKUP");
        if (auth_rc != EOK) return auth_rc;
        if (payload_size < sizeof(requested) ||
            reply_capacity < (sizeof(*reply) + sizeof(*lookup_out))) return EBADMSG;
        memcpy(&requested, _IO_INPUT_PAYLOAD(msg), sizeof(requested));
        if (requested.request_id == 0u) return EINVAL;
        if (pf4_r22_ledger_lookup_request(g_clinical_ledger,
                                          requested.request_id,
                                          lookup_out) != 0)
            return errno == ENOENT ? ENOENT : EIO;
        nbytes = sizeof(*lookup_out);
    } else if (msg->i.dcmd == PF4_R22_DCMD_BEGIN_IDEMPOTENT ||
               msg->i.dcmd == PF4_R22_DCMD_COMMIT_IDEMPOTENT) {
        pf4_r22_transaction_t requested;
        pf4_r22_transaction_t *result =
            (pf4_r22_transaction_t *)_IO_OUTPUT_PAYLOAD(reply_msg);
        pf4_r22_request_outcome_t existing;
        uint64_t ledger_sequence = 0u;
        uint32_t mismatch;
        int auth_rc;
        int is_commit = (msg->i.dcmd == PF4_R22_DCMD_COMMIT_IDEMPOTENT);

        auth_rc = pf_r22_require_meter(ctp, is_commit ? "COMMIT_IDEMPOTENT" :
                                                       "BEGIN_IDEMPOTENT");
        if (auth_rc != EOK) return auth_rc;
        if (payload_size < sizeof(requested) ||
            reply_capacity < (sizeof(*reply) + sizeof(*result))) return EBADMSG;
        memset(&requested, 0, sizeof(requested));
        memcpy(&requested, _IO_INPUT_PAYLOAD(msg), sizeof(requested));
        requested.patient[PF4_R21_PATIENT_MAX - 1u] = '\0';

        if (requested.request_id == 0u ||
            requested.expected_session_id == 0u ||
            requested.patient[0] == '\0' ||
            requested.measurement.reserved != 0u ||
            requested.measurement.sensor_kind == 0u ||
            requested.measurement.unit_code == 0u)
            return EINVAL;

        errno = 0;
        if (pf4_r22_ledger_lookup_request(g_clinical_ledger,
                                          requested.request_id,
                                          &existing) == 0) {
            mismatch = pf_r22_conflict_flags(&existing, &requested, is_commit);
            if (mismatch != 0u) {
                if (pf4_r22_ledger_append_conflict(g_clinical_ledger,
                                                   g_boot_epoch,
                                                   requested.request_id,
                                                   is_commit ? requested.acquisition_id : 0u,
                                                   requested.expected_session_id,
                                                   requested.patient,
                                                   &requested.measurement,
                                                   mismatch,
                                                   (uint32_t)ctp->info.pid,
                                                   (uint32_t)ctp->info.type_id,
                                                   &ledger_sequence) != 0) {
                    printf("PF4_R22_LEDGER_WRITE=FAIL event=CONFLICT request=%llu errno=%d\n",
                           (unsigned long long)requested.request_id, errno);
                    fflush(stdout);
                    return EIO;
                }
                printf("PF4_R22_DURABLE event=CONFLICT sequence=%llu request=%llu flags=%u fsync=PASS readback=PASS\n",
                       (unsigned long long)ledger_sequence,
                       (unsigned long long)requested.request_id,
                       (unsigned)mismatch);
                fflush(stdout);
                return EEXIST;
            }

            if (!is_commit || existing.outcome != PF4_R21_OUTCOME_IN_PROGRESS) {
                if (pf4_r22_ledger_append_replay(g_clinical_ledger,
                                                 g_boot_epoch,
                                                 existing.request_id,
                                                 existing.acquisition_id,
                                                 existing.session_id,
                                                 existing.patient,
                                                 &existing.measurement,
                                                 is_commit ? PF4_R22_FLAG_REPLAY_COMMIT :
                                                             PF4_R22_FLAG_REPLAY_BEGIN,
                                                 (uint32_t)ctp->info.pid,
                                                 (uint32_t)ctp->info.type_id,
                                                 &ledger_sequence) != 0) {
                    printf("PF4_R22_LEDGER_WRITE=FAIL event=REPLAY request=%llu errno=%d\n",
                           (unsigned long long)requested.request_id, errno);
                    fflush(stdout);
                    return EIO;
                }
                if (pf4_r22_ledger_lookup_request(g_clinical_ledger,
                                                  requested.request_id,
                                                  &existing) != 0)
                    return EIO;

                if (!is_commit &&
                    (uint32_t)(existing.acquisition_id >> 32) == g_boot_epoch &&
                    existing.outcome != PF4_R21_OUTCOME_REACQUIRE_REQUIRED) {
                    ocb->acquisition_id = existing.acquisition_id;
                    pf_copy_name(ocb->acquisition_patient, existing.patient);
                    ocb->acquisition_session = existing.session_id;
                    ocb->acquisition_state =
                        existing.outcome == PF4_R21_OUTCOME_COMMITTED ? 2u : 1u;
                }

                *result = requested;
                pf_r22_fill_tx(result, &existing, 1u);
                nbytes = sizeof(*result);
                printf("PF4_R22_DURABLE event=REPLAY_%s sequence=%llu request=%llu acquisition=%llu outcome=%s replay_count=%u fsync=PASS readback=PASS\n",
                       is_commit ? "COMMIT" : "BEGIN",
                       (unsigned long long)ledger_sequence,
                       (unsigned long long)existing.request_id,
                       (unsigned long long)existing.acquisition_id,
                       pf_r22_outcome_name(existing.outcome),
                       (unsigned)existing.replay_count);
                fflush(stdout);
            }
        } else if (errno == ENOENT) {
            uint32_t next_local;
            uint64_t next_acquisition;

            if (is_commit) return ENOENT;
            if((r4_entry_token&3u)!=R4_ACTIVE || atomic_load(&r4_gate)!=r4_entry_token)return r4_token_error(r4_entry_token);
            if (requested.acquisition_id != 0u) return EINVAL;

            if (ocb->bound_session == 0u ||
                ocb->bound_session != g_current_session ||
                strcmp(ocb->bound_patient, g_current_patient) != 0 ||
                requested.expected_session_id != ocb->bound_session ||
                strcmp(requested.patient, ocb->bound_patient) != 0) {
                return EACCES;
            }
            if (ocb->acquisition_state != 0u) return EBUSY;
            if (g_next_local_acquisition == UINT32_MAX) return EOVERFLOW;

            next_local = g_next_local_acquisition + 1u;
            next_acquisition = pf_epoch_id(next_local);

            int gate_rc=r4_admit(requested.request_id,next_acquisition,requested.patient,requested.expected_session_id);
            if(gate_rc!=EOK)return gate_rc;
            if (pf4_r22_ledger_append_begin(g_clinical_ledger,
                                            g_boot_epoch,
                                            requested.patient,
                                            requested.expected_session_id,
                                            next_acquisition,
                                            requested.request_id,
                                            &requested.measurement,
                                            (uint32_t)ctp->info.pid,
                                            (uint32_t)ctp->info.type_id,
                                            &ledger_sequence) != 0) {
                printf("PF4_R22_LEDGER_WRITE=FAIL event=BEGIN request=%llu errno=%d\n",
                       (unsigned long long)requested.request_id, errno);
                fflush(stdout);
                return EIO;
            }

            g_next_local_acquisition = next_local;
            ocb->acquisition_id = next_acquisition;
            pf_copy_name(ocb->acquisition_patient, requested.patient);
            ocb->acquisition_session = requested.expected_session_id;
            ocb->acquisition_state = 1u;

            if (pf4_r22_ledger_lookup_request(g_clinical_ledger,
                                              requested.request_id,
                                              &existing) != 0) return EIO;
            *result = requested;
            pf_r22_fill_tx(result, &existing, 0u);
            nbytes = sizeof(*result);

            printf("PF4_R22_DURABLE event=BEGIN sequence=%llu request=%llu acquisition=%llu patient=%s session=%llu payload_hash=%llu value_milli=%lld fsync=PASS readback=PASS\n",
                   (unsigned long long)ledger_sequence,
                   (unsigned long long)requested.request_id,
                   (unsigned long long)next_acquisition,
                   requested.patient,
                   (unsigned long long)requested.expected_session_id,
                   (unsigned long long)existing.payload_hash,
                   (long long)requested.measurement.value_milli);
            fflush(stdout);
            pf_r22_evidence_failpoint("BEGIN", requested.request_id);
        } else {
            return EIO;
        }

        if (is_commit && existing.outcome == PF4_R21_OUTCOME_IN_PROGRESS) {
            uint32_t ledger_flags = 0u;
            if (ocb->acquisition_state != 1u ||
                ocb->acquisition_id != existing.acquisition_id ||
                ocb->acquisition_session != existing.session_id ||
                strcmp(ocb->acquisition_patient, existing.patient) != 0)
                return ESTALE;

            if (existing.session_id != g_current_session ||
                strcmp(existing.patient, g_current_patient) != 0)
                ledger_flags |= PF4_R21_FLAG_LATE_PRESERVED;

            if (pf4_r21_ledger_append_commit(g_clinical_ledger,
                                             g_boot_epoch,
                                             existing.acquisition_id,
                                             ledger_flags,
                                             (uint32_t)ctp->info.pid,
                                             (uint32_t)ctp->info.type_id,
                                             &ledger_sequence) != 0)
                return EIO;

            ocb->acquisition_state = 2u;
            if (pf4_r22_ledger_lookup_request(g_clinical_ledger,
                                              existing.request_id,
                                              &existing) != 0) return EIO;
            *result = requested;
            pf_r22_fill_tx(result, &existing, 0u);
            nbytes = sizeof(*result);

            printf("PF4_R22_DURABLE event=COMMIT sequence=%llu request=%llu acquisition=%llu outcome=COMMITTED late_preserved=%u fsync=PASS readback=PASS\n",
                   (unsigned long long)ledger_sequence,
                   (unsigned long long)existing.request_id,
                   (unsigned long long)existing.acquisition_id,
                   (unsigned)((ledger_flags & PF4_R21_FLAG_LATE_PRESERVED) != 0u));
            fflush(stdout);
            pf_r22_evidence_failpoint("COMMIT", existing.request_id);
        }
    } else if (msg->i.dcmd == PF4_R21_DCMD_SUMMARY) {
        pf4_r21_summary_t *summary_out = (pf4_r21_summary_t *)_IO_OUTPUT_PAYLOAD(reply_msg);
        int auth_rc = pf_r21_require_registrar(ctp, "SUMMARY");
        if (auth_rc != EOK) return auth_rc;
        if (reply_capacity < (sizeof(*reply) + sizeof(*summary_out))) return EINVAL;
        if (pf4_r21_ledger_summary(g_clinical_ledger, summary_out) != 0) return EIO;
        nbytes = sizeof(*summary_out);
    } else if (msg->i.dcmd == PF4_R21_DCMD_LOOKUP) {
        pf4_r21_outcome_t requested;
        pf4_r21_outcome_t *lookup_out = (pf4_r21_outcome_t *)_IO_OUTPUT_PAYLOAD(reply_msg);
        int auth_rc = pf_r21_require_registrar(ctp, "LOOKUP");
        if (auth_rc != EOK) return auth_rc;
        if (payload_size < sizeof(requested) || reply_capacity < (sizeof(*reply) + sizeof(*lookup_out))) return EBADMSG;
        memcpy(&requested, _IO_INPUT_PAYLOAD(msg), sizeof(requested));
        if (requested.acquisition_id == 0u) return EINVAL;
        if (pf4_r21_ledger_lookup(g_clinical_ledger, requested.acquisition_id, lookup_out) != 0)
            return errno == ENOENT ? ENOENT : EIO;
        nbytes = sizeof(*lookup_out);
    } else if (msg->i.dcmd == PF_F3B_DCMD_SET_PATIENT) {
        pf_f3b_set_patient_t requested;
        pf_f3b_set_patient_t *in;
        int auth_rc;

        if (payload_size < sizeof(requested)) {
            return EBADMSG;
        }

        in = (pf_f3b_set_patient_t *)_IO_INPUT_PAYLOAD(msg);

        memset(&requested, 0, sizeof(requested));
        memcpy(&requested, in, sizeof(requested));

        requested.patient[PF_F3B_NAME_MAX - 1] = '\0';
        requested.claimed_role[PF_F3B_ROLE_MAX - 1] = '\0';

        if (requested.patient[0] == '\0') {
            return EINVAL;
        }

        auth_rc = pf_authorize_set_patient(ctp, &requested);
        if (auth_rc != EOK) {
            return auth_rc;
        }

        if (g_local_session == UINT32_MAX) {
            return EOVERFLOW;
        }
        {
            uint32_t next_local = g_local_session + 1u;
            uint64_t next_session = pf_epoch_id(next_local);
            uint64_t ledger_sequence = 0u;
            if (pf_r3_append_transition(g_clinical_ledger, g_boot_epoch,
                                                 requested.patient, next_session,
                                                 (uint32_t)ctp->info.pid,
                                                 (uint32_t)ctp->info.type_id,
                                                 &ledger_sequence) != 0) {
                printf("PF4_R21_LEDGER_WRITE=FAIL event=TRANSITION errno=%d\n", errno);
                fflush(stdout);
                return EIO;
            }
            r4_hook("C3",requested.patient);
            g_local_session = next_local;
            g_current_session = next_session;
            pf_copy_name(g_current_patient, requested.patient);
            r4_activate();
            r3_identity(g_current_patient,g_current_session,ledger_sequence);
            printf("PF5A_R2_LINEARIZED patient=%s session=%llu sequence=%llu\n",
                   g_current_patient, (unsigned long long)g_current_session,
                   (unsigned long long)ledger_sequence);
            printf("PF4_R21_DURABLE event=TRANSITION sequence=%llu patient=%s session=%llu fsync=PASS readback=PASS\n",
                   (unsigned long long)ledger_sequence, g_current_patient,
                   (unsigned long long)g_current_session);
            fflush(stdout);
        }

        printf("PF_F3B_PATIENT_TRANSITION patient=%s session=%llu "
               "kernel_pid=%d kernel_type=%u\n",
               g_current_patient,
               (unsigned long long)g_current_session,
               (int)ctp->info.pid,
               (unsigned)ctp->info.type_id);
        fflush(stdout);

        nbytes = 0;
    } else if (msg->i.dcmd == PF_F3B_DCMD_GET_BINDING) {
        if(ocb->acquisition_state==0u && ((r4_entry_token&3u)!=R4_ACTIVE || atomic_load(&r4_gate)!=r4_entry_token))return r4_token_error(r4_entry_token);
        if (reply_capacity < (sizeof(*reply) + sizeof(*out))) {
            return EINVAL;
        }

        pf_fill_binding(out,
                        ocb->bound_patient,
                        ocb->bound_session,
                        ocb->acquisition_id,
                        ocb->acquisition_state);

        nbytes = sizeof(*out);
    } else if (msg->i.dcmd == PF_F3B_DCMD_BEGIN) {
        if(ocb->acquisition_state==0u && ((r4_entry_token&3u)!=R4_ACTIVE || atomic_load(&r4_gate)!=r4_entry_token))return r4_token_error(r4_entry_token);
        if (reply_capacity < (sizeof(*reply) + sizeof(*out))) {
            return EINVAL;
        }

        if (ocb->bound_session == 0 ||
            ocb->bound_session != g_current_session ||
            strcmp(ocb->bound_patient, g_current_patient) != 0) {
            uint64_t ledger_sequence = 0u;
            if (pf4_r21_ledger_append_refused_stale(g_clinical_ledger, g_boot_epoch,
                                                    ocb->bound_patient, ocb->bound_session,
                                                    g_current_patient, g_current_session,
                                                    (uint32_t)ctp->info.pid,
                                                    (uint32_t)ctp->info.type_id,
                                                    &ledger_sequence) != 0) {
                printf("PF4_R21_LEDGER_WRITE=FAIL event=REFUSED_STALE errno=%d\n", errno);
                fflush(stdout);
                return EIO;
            }
            printf("PF4_R21_DURABLE event=REFUSED_STALE sequence=%llu bound=%s/%llu current=%s/%llu fsync=PASS readback=PASS\n",
                   (unsigned long long)ledger_sequence, ocb->bound_patient,
                   (unsigned long long)ocb->bound_session, g_current_patient,
                   (unsigned long long)g_current_session);
            fflush(stdout);
            printf("PF_F3B_STALE_BEGIN_REFUSED kernel_pid=%d kernel_type=%u "
                   "bound=%s/%llu current=%s/%llu\n",
                   (int)ctp->info.pid,
                   (unsigned)ctp->info.type_id,
                   ocb->bound_patient,
                   (unsigned long long)ocb->bound_session,
                   g_current_patient,
                   (unsigned long long)g_current_session);
            fflush(stdout);
            return EACCES;
        }

        if (ocb->acquisition_state == 1) {
            return EBUSY;
        }

        if (ocb->acquisition_state == 2) {
            return EALREADY;
        }

        if (g_next_local_acquisition == UINT32_MAX) {
            return EOVERFLOW;
        }
        {
            uint32_t next_local = g_next_local_acquisition + 1u;
            uint64_t next_acquisition = pf_epoch_id(next_local);
            uint64_t ledger_sequence = 0u;
            /* Legacy clients do not supply an idempotency key. R21 uses the
             * globally unique acquisition ID as their durable request key. */
            int gate_rc=r4_admit(next_acquisition,next_acquisition,ocb->bound_patient,ocb->bound_session);
            if(gate_rc!=EOK)return gate_rc;
            if (pf4_r21_ledger_append_begin(g_clinical_ledger, g_boot_epoch,
                                            ocb->bound_patient, ocb->bound_session,
                                            next_acquisition, next_acquisition,
                                            (uint32_t)ctp->info.pid,
                                            (uint32_t)ctp->info.type_id,
                                            &ledger_sequence) != 0) {
                printf("PF4_R21_LEDGER_WRITE=FAIL event=BEGIN errno=%d\n", errno);
                fflush(stdout);
                return EIO;
            }
            g_next_local_acquisition = next_local;
            ocb->acquisition_id = next_acquisition;
            pf_copy_name(ocb->acquisition_patient, ocb->bound_patient);
            ocb->acquisition_session = ocb->bound_session;
            ocb->acquisition_state = 1;
            printf("PF4_R21_DURABLE event=BEGIN sequence=%llu acquisition=%llu patient=%s session=%llu fsync=PASS readback=PASS\n",
                   (unsigned long long)ledger_sequence,
                   (unsigned long long)ocb->acquisition_id,
                   ocb->acquisition_patient,
                   (unsigned long long)ocb->acquisition_session);
            fflush(stdout);
        }

        pf_fill_binding(out,
                        ocb->acquisition_patient,
                        ocb->acquisition_session,
                        ocb->acquisition_id,
                        ocb->acquisition_state);

        nbytes = sizeof(*out);

        printf("PF_F3B_BEGIN acquisition=%llu patient=%s session=%llu "
               "kernel_pid=%d kernel_type=%u\n",
               (unsigned long long)ocb->acquisition_id,
               ocb->acquisition_patient,
               (unsigned long long)ocb->acquisition_session,
               (int)ctp->info.pid,
               (unsigned)ctp->info.type_id);
        fflush(stdout);
    } else if (msg->i.dcmd == PF_F3B_DCMD_COMMIT) {
        if (reply_capacity < (sizeof(*reply) + sizeof(*out))) {
            return EINVAL;
        }

        if (ocb->acquisition_state == 0) {
            return ENOENT;
        }

        if (ocb->acquisition_state == 2) {
            return EALREADY;
        }

        {
            uint32_t ledger_flags = 0u;
            uint64_t ledger_sequence = 0u;
            if (ocb->acquisition_session != g_current_session ||
                strcmp(ocb->acquisition_patient, g_current_patient) != 0)
                ledger_flags |= PF4_R21_FLAG_LATE_PRESERVED;
            if (pf4_r21_ledger_append_commit(g_clinical_ledger, g_boot_epoch,
                                             ocb->acquisition_id, ledger_flags,
                                             (uint32_t)ctp->info.pid,
                                             (uint32_t)ctp->info.type_id,
                                             &ledger_sequence) != 0) {
                printf("PF4_R21_LEDGER_WRITE=FAIL event=COMMIT acquisition=%llu errno=%d\n",
                       (unsigned long long)ocb->acquisition_id, errno);
                fflush(stdout);
                return EIO;
            }
            ocb->acquisition_state = 2;
            printf("PF4_R21_DURABLE event=COMMIT sequence=%llu acquisition=%llu patient=%s session=%llu late_preserved=%u fsync=PASS readback=PASS\n",
                   (unsigned long long)ledger_sequence,
                   (unsigned long long)ocb->acquisition_id,
                   ocb->acquisition_patient,
                   (unsigned long long)ocb->acquisition_session,
                   (unsigned)((ledger_flags & PF4_R21_FLAG_LATE_PRESERVED) != 0u));
            fflush(stdout);
        }

        pf_fill_binding(out,
                        ocb->acquisition_patient,
                        ocb->acquisition_session,
                        ocb->acquisition_id,
                        ocb->acquisition_state);

        nbytes = sizeof(*out);

        printf("PF_F3B_COMMIT acquisition=%llu patient=%s session=%llu "
               "current=%s/%llu kernel_pid=%d kernel_type=%u\n",
               (unsigned long long)ocb->acquisition_id,
               ocb->acquisition_patient,
               (unsigned long long)ocb->acquisition_session,
               g_current_patient,
               (unsigned long long)g_current_session,
               (int)ctp->info.pid,
               (unsigned)ctp->info.type_id);
        fflush(stdout);
    } else {
        return ENOSYS;
    }

    memset(reply, 0, sizeof(*reply));
    reply->ret_val = EOK;

    ctp->iov[0].iov_base = (void *)reply;
    ctp->iov[0].iov_len = sizeof(*reply) + nbytes;

    return _RESMGR_NPARTS(1);
}

#include "pf5a_r2_control.inc"

/* A single mutex covers ALL mutable patient/session and acquisition state
 * while the actual QNX dispatch layer uses multiple workers. This includes
 * SET_PATIENT and BEGIN/COMMIT serialization. OCB allocation takes the same
 * mutex so new bindings cannot observe torn patient/session pairs.
 */
static int pf_io_devctl(resmgr_context_t *ctp, io_devctl_t *msg,
                        IOFUNC_OCB_T *ocb) {
    int rc;
    r4_entry_token=r4_dispatch_token;
    r5_audit_entry(ctp,msg);
    rc = iofunc_devctl_default(ctp, msg, &ocb->hdr);
    if (rc != _RESMGR_DEFAULT) return rc;
    /* Strategy A: no data-plane route to a patient transition. */
    if (msg->i.dcmd == PF_F3B_DCMD_SET_PATIENT) return ENOTSUP;
#ifdef PF5A_R2_EVIDENCE
    if (g_r2_hold_data && msg->i.dcmd == PF_F3B_DCMD_GET_BINDING &&
        access("/tmp/pf5a_r2_arm", F_OK) == 0) {
        unsigned entered = atomic_fetch_add(&g_r2_data_entries, 1u) + 1u;
        printf("PF5A_R2_DATA_ENTER count=%u tid=%lu\n", entered,
               (unsigned long)pthread_self());
        fflush(stdout);
    }
#endif
    if (pthread_mutex_lock(&g_transition_mutex) != 0) return EBUSY;
#ifdef PF5A_R2_EVIDENCE
    if (g_r2_hold_data && msg->i.dcmd == PF_F3B_DCMD_GET_BINDING &&
        access("/tmp/pf5a_r2_arm", F_OK) == 0) {
        struct timespec pause = {0, 100000000};
        unsigned attempts = 0;
        printf("PF5A_R2_DATA_HOLDS_TRANSITION_MUTEX tid=%lu count_flags=%u\n",
               (unsigned long)pthread_self(), (unsigned)g_transition_mutex.__u.__count);
        fflush(stdout);
        while (access("/tmp/pf5a_r2_release", F_OK) != 0) {
            if (errno != ENOENT || ++attempts > 600u) {
                fprintf(stderr,"PF5A_R2_EVIDENCE=FAIL reason=RELEASE_MISSING\n");
                exit(74);
            }
            while (nanosleep(&pause, &pause) != 0 && errno == EINTR) { }
            pause.tv_sec=0; pause.tv_nsec=100000000;
        }
    }
#endif
    if (pf4_r20_owner_assert() != 0) {
        (void)pthread_mutex_unlock(&g_transition_mutex);
        return EIO;
    }
    printf("PF4_R20_DISPATCH_MESSAGE tid=%" PRIuPTR " pid=%d cmd=%u\n",
           (uintptr_t)pthread_self(), (int)ctp->info.pid,
           (unsigned)msg->i.dcmd);
    fflush(stdout);
    rc = pf_io_devctl_serialized(ctp, msg, ocb);
    r5_audit_exit(ctp,ocb,rc);
    if (pf4_r20_owner_assert() != 0) {
        /* If the ownership descriptor itself has gone invalid, refuse
         * responses instead of issuing an unauthenticated success. */
        rc = EIO;
    }
    (void)pthread_mutex_unlock(&g_transition_mutex);
    return rc;
}

static dispatch_context_t *pf_r20_context_alloc(dispatch_t *dpp) {
    dispatch_context_t *ctp = dispatch_context_alloc(dpp);
    if (ctp) {
        printf("PF4_R20_DISPATCH_CONTEXT tid=%" PRIuPTR "\n", (uintptr_t)pthread_self());
        fflush(stdout);
    }
    return ctp;
}

int main(int argc, char **argv)
{
#ifdef PF4_R22_EVIDENCE_FAULTS
    if (argc == 4 && strcmp(argv[1], "--fail-after") == 0) {
        char *end = NULL;
        unsigned long long q;
        if (strcmp(argv[2], "BEGIN") != 0 && strcmp(argv[2], "COMMIT") != 0) {
            fprintf(stderr, "PF4_R22_FAILPOINT_CONFIG=FAIL reason=EVENT\n");
            return 64;
        }
        errno = 0;
        q = strtoull(argv[3], &end, 10);
        if (errno != 0 || !end || *end != '\0' || q == 0u) {
            fprintf(stderr, "PF4_R22_FAILPOINT_CONFIG=FAIL reason=REQUEST\n");
            return 64;
        }
        snprintf(g_r22_fail_after, sizeof(g_r22_fail_after), "%s", argv[2]);
        g_r22_fail_request = (uint64_t)q;
        printf("PF4_R22_FAILPOINT_CONFIG=PASS after=%s request=%llu\n",
               g_r22_fail_after, (unsigned long long)g_r22_fail_request);
        fflush(stdout);
    } else if (argc != 1) {
        fprintf(stderr, "PF4_R22_FAILPOINT_CONFIG=FAIL reason=USAGE\n");
        return 64;
    }
#else
    if (argc != 1) {
        fprintf(stderr, "PF4_R22_SERVER=FAIL reason=UNEXPECTED_ARGUMENTS\n");
        return 64;
    }
    (void)argv;
#endif
    dispatch_t *dpp;
    thread_pool_attr_t pool_attr;
    thread_pool_t *pool;
    resmgr_attr_t resmgr_attr;
    resmgr_connect_funcs_t connect_funcs;
    resmgr_io_funcs_t io_funcs;
    bool perms_set = false;
    int id;

    setvbuf(stdout, NULL, _IOLBF, 0);
    atomic_init(&r4_gate,R4_UNASSIGNED);
    for(unsigned id=0;id<R3_CAPACITY;id++){r3_records[id].trial=0;atomic_init(&r3_complete[id],0u);}
    r3_trace_on=getenv("PF5A_R3_TRACE")!=NULL;
    fprintf(stdout,"R4_ATOMIC_LOCK_FREE=%d\n",atomic_is_lock_free(&r4_gate));
#ifdef PF5A_R2_EVIDENCE
    g_r2_hold_data = getenv("PF5A_R2_HOLD") != NULL;
#endif

    if (pf_init_policy() != 0) {
        return 2;
    }

    /* R20 ownership guard acquired BEFORE journal reservation, across the
     * entire lifetime of this server. A second cooperative instance can
     * never consume an epoch while the first owns the journal. */
    if (pf4_r20_owner_acquire(PF4_R13_EPOCH_PATH) != 0) {
        fprintf(stderr, "PF4_R20_OWNER=DENIED errno=%d\n", errno);
        fprintf(stderr, "PF4_R13_BOOT_EPOCH=FAIL reason=JOURNAL_NOT_RESERVED errno=%d\n", errno);
        fflush(stderr);
        return 10;
    }
    printf("PF4_R20_OWNER=PASS mode=FLOCK_NONBLOCK journal=EXISTING\n");
    fflush(stdout);
    /* R21 validates the clinical ledger BEFORE consuming a new epoch. A torn,
     * corrupt, missing, or path-replaced ledger therefore cannot advance the
     * authority journal merely by causing repeated failed restarts. */
    if (pf4_r21_ledger_open(&g_clinical_ledger) != 0) {
        fprintf(stderr, "PF4_R21_LEDGER_OPEN=FAIL errno=%d\n", errno);
        fflush(stderr);
        return 11;
    }
    {
        pf4_r21_summary_t pre;
        if (pf4_r21_ledger_summary(g_clinical_ledger, &pre) != 0) {
            fprintf(stderr, "PF4_R21_LEDGER_OPEN=FAIL reason=SUMMARY errno=%d\n", errno);
            return 11;
        }
        printf("PF4_R21_LEDGER_OPEN=PASS records=%llu max_sequence=%llu integrity=PASS\n",
               (unsigned long long)pre.records, (unsigned long long)pre.max_sequence);
        fflush(stdout);
    }
    /* Reservation MUST finish before endpoint registration or client traffic.
     * This process is QNX security type patientfence_server_t, not shell/root.
     * Fresh servers never automatically provision a missing journal. */
    uint64_t acknowledged_epoch = 0;
    if (pf4_r13_reserve(&acknowledged_epoch) != 0 ||
        acknowledged_epoch == 0 || acknowledged_epoch > UINT32_MAX - 1u) {
        fprintf(stderr, "PF4_R13_BOOT_EPOCH=FAIL reason=JOURNAL_NOT_RESERVED errno=%d\n", errno);
        fflush(stderr);
        return 10;
    }
    if (pf4_r20_owner_assert() != 0) {
        fprintf(stderr, "PF4_R20_OWNER=LOST_BEFORE_ATTACH errno=%d\n", errno);
        return 12;
    }
    g_boot_epoch = (uint32_t)acknowledged_epoch;
    printf("PF4_R13_BOOT_EPOCH=PASS epoch=%u fsync=PASS\n", g_boot_epoch);
    printf("PF4_R13_NAMESPACE=PASS epoch=%u first_session=%llu first_acquisition=%llu\n",
           g_boot_epoch,
           (unsigned long long)pf_epoch_id(1u),
           (unsigned long long)pf_epoch_id(5001u));
    fflush(stdout);

    {
        uint64_t recovered = 0u, recovery_sequence = 0u, start_sequence = 0u;
        pf4_r21_summary_t after_recovery;
        if (pf4_r21_ledger_bind_epoch(g_clinical_ledger, g_boot_epoch,
                                      &recovered, &recovery_sequence) != 0) {
            fprintf(stderr, "PF4_R21_LEDGER_BIND=FAIL epoch=%u errno=%d\n",
                    g_boot_epoch, errno);
            fflush(stderr);
            return 13;
        }
        if (pf4_r21_ledger_append_server_start(g_clinical_ledger, g_boot_epoch,
                                               &start_sequence) != 0 ||
            pf4_r21_ledger_summary(g_clinical_ledger, &after_recovery) != 0) {
            fprintf(stderr, "PF4_R21_SERVER_START_DURABLE=FAIL epoch=%u errno=%d\n",
                    g_boot_epoch, errno);
            fflush(stderr);
            return 13;
        }
        printf("PF4_R21_RECOVERY=PASS epoch=%u reacquire_marked=%llu last_recovery_sequence=%llu\n",
               g_boot_epoch, (unsigned long long)recovered,
               (unsigned long long)recovery_sequence);
        printf("PF4_R21_SERVER_START_DURABLE=PASS epoch=%u sequence=%llu records=%llu fsync=PASS readback=PASS\n",
               g_boot_epoch, (unsigned long long)start_sequence,
               (unsigned long long)after_recovery.records);
        fflush(stdout);
    }

    dpp = dispatch_create();
    if (dpp == NULL) {
        perror("dispatch_create");
        return 1;
    }

    memset(&g_mount_funcs, 0, sizeof(g_mount_funcs));
    g_mount_funcs.nfuncs = _IOFUNC_NFUNCS;
    g_mount_funcs.ocb_calloc = pf_ocb_calloc;
    g_mount_funcs.ocb_free = pf_ocb_free;

    if (iofunc_mount_init(&g_mount, sizeof(g_mount)) == -1) {
        perror("iofunc_mount_init");
        return 1;
    }

    g_mount.funcs = &g_mount_funcs;

    iofunc_attr_init(&g_attr, S_IFCHR | 0666, NULL, NULL);
    g_attr.mount = &g_mount;

    memset(&resmgr_attr, 0, sizeof(resmgr_attr));
    resmgr_attr.nparts_max = 1;
    resmgr_attr.msg_max_size = 2048;

    iofunc_func_init(_RESMGR_CONNECT_NFUNCS,
                     &connect_funcs,
                     _RESMGR_IO_NFUNCS,
                     &io_funcs);

    io_funcs.devctl = pf_io_devctl;

    id = secpol_resmgr_attach(NULL,
                              dpp,
                              &resmgr_attr,
                              PF_F3B_PATH,
                              _FTYPE_ANY,
                              0,
                              &connect_funcs,
                              &io_funcs,
                              &g_attr,
                              &perms_set);

    if (id == -1) {
        perror("secpol_resmgr_attach");
        return 1;
    }

    if (pf_r2_start_control() != 0) {
        fprintf(stderr, "PF5A_R2_CONTROL_START=FAIL errno=%d\n", errno);
        return 70;
    }

    /* Bounded real QNX dispatch workers; each context belongs to a thread.
     * The global state mutex serializes the protocol linearization point.
     * No dynamic/unbounded thread creation. */
    memset(&pool_attr, 0, sizeof(pool_attr));
    pool_attr.handle = dpp;
    pool_attr.context_alloc = pf_r20_context_alloc;
    pool_attr.block_func = dispatch_block;
    pool_attr.unblock_func = dispatch_unblock;
    pool_attr.handler_func = r4_data_dispatch;
    pool_attr.context_free = dispatch_context_free;
    pool_attr.lo_water = 3;
    pool_attr.hi_water = 4;
    pool_attr.increment = 1;
    pool_attr.maximum = 4;
    /* R20B: KEEP the lifetime-owner thread inside the worker pool.
     * Flags 0 lets thread_pool_start() return immediately, so main exits,
     * releasing the exclusive lock and registered endpoint. This was the
     * exact R20A server-lifetime failure. QNX SDP 8.0 documented behavior.
     * No daemonization, thread-pool bypass, or artificial process keeper.
     */
    pool = thread_pool_create(&pool_attr, POOL_FLAG_USE_SELF);
    if (!pool) {
        perror("thread_pool_create");
        return 1;
    }
    printf("PF4_R20_POOL=CONFIGURED low=3 high=4 maximum=4\n");
    printf("PF_F3B_SERVER_READY path=%s server_type=%u perms_set=%d\n",
           PF_F3B_PATH,
           (unsigned)g_server_type,
           perms_set ? 1 : 0);
    fflush(stdout);
    printf("PF4_R20_POOL=STARTING lifecycle=USE_SELF owner=HELD\n");
    fflush(stdout);
    fprintf(stdout,"PF5A_R4_READY pid=%d gate=%llu\n",(int)getpid(),(unsigned long long)atomic_load(&r4_gate));
    (void)fflush(stdout);
    /* With POOL_FLAG_USE_SELF this becomes a dispatch worker and should
     * never return during normal operation. Any return fails closed: never
     * report a successful zero exit after the owner lock disappears. */
    {
        int pool_rc = thread_pool_start(pool);
        fprintf(stderr, "PF4_R20_POOL=UNEXPECTED_RETURN rc=%d errno=%d\n",
                pool_rc, errno);
        fflush(stderr);
    }
    pf4_r21_ledger_close(g_clinical_ledger);
    g_clinical_ledger = NULL;
    pf4_r20_owner_release();
    return 15;
}
