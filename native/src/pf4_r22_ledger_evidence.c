/* PatientFence PF-F4 R21 durable clinical acquisition/outcome ledger.
 *
 * Design goals:
 *   - append-only, fixed-size, CRC-chained records;
 *   - every clinically relevant decision is fsync-acknowledged and read back
 *     before the caller may report success/refusal;
 *   - strict startup validation (no torn tail, no sequence gap, no bad CRC,
 *     no invalid state transition);
 *   - incomplete acquisitions from an older server epoch are durably marked
 *     REACQUIRE_REQUIRED before a replacement endpoint can become ready;
 *   - cross-file epoch asymmetry is fail-closed: a newly reserved boot epoch
 *     must be strictly newer than every writer/acquisition epoch in the ledger;
 *   - pathname replacement is detected against the inode opened at startup.
 *
 * This is NOT a cryptographic tamper log and NOT a whole-system rollback
 * anchor. An attacker able to rewrite all state consistently remains outside
 * R21's proved threat model.
 */
#define _POSIX_C_SOURCE 200809L
#include "pf4_r22_ledger.h"

#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

#define PF4_R21_VERSION 1u
#define PF4_R21_SENTINEL UINT32_C(0x52323121)
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <time.h>
#include "r4_hook.h"
static const uint8_t k_magic[8] = {'P','F','4','R','2','1','L','G'};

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
} pf4_r21_entry_t;

struct pf4_r21_ledger {
    int fd;
    dev_t dev;
    ino_t ino;
    const char *path;
    uint64_t record_count;
    uint64_t next_sequence;
    uint32_t previous_crc;
    uint32_t max_seen_epoch;
    uint32_t current_epoch;
    int poisoned;
    pf4_r21_entry_t *entries;
    size_t entry_count;
    size_t entry_capacity;
    pf4_r21_summary_t summary;
    uint64_t replay_events;
    uint64_t conflict_events;
};

static void e32(uint8_t *p, uint32_t v) {
    unsigned i;
    for (i = 0; i < 4; ++i) p[i] = (uint8_t)(v >> (8u * i));
}
static void e64(uint8_t *p, uint64_t v) {
    unsigned i;
    for (i = 0; i < 8; ++i) p[i] = (uint8_t)(v >> (8u * i));
}
static uint32_t d32(const uint8_t *p) {
    uint32_t v = 0; unsigned i;
    for (i = 0; i < 4; ++i) v |= (uint32_t)p[i] << (8u * i);
    return v;
}
static uint64_t d64(const uint8_t *p) {
    uint64_t v = 0; unsigned i;
    for (i = 0; i < 8; ++i) v |= (uint64_t)p[i] << (8u * i);
    return v;
}
static uint32_t crc32_buf(const uint8_t *p, size_t n) {
    uint32_t x = UINT32_MAX; size_t i; int b;
    for (i = 0; i < n; ++i) {
        x ^= p[i];
        for (b = 0; b < 8; ++b)
            x = (x >> 1) ^ ((x & 1u) ? UINT32_C(0xedb88320) : 0u);
    }
    return ~x;
}

_Static_assert(sizeof(pf4_r22_measurement_t) == 32u, "R22 measurement envelope must be exactly 32 bytes");

static void measurement_encode(uint8_t out[32], const pf4_r22_measurement_t *m) {
    memset(out, 0, 32u);
    if (!m) return;
    e64(out + 0, m->captured_monotonic_ns);
    e64(out + 8, (uint64_t)m->value_milli);
    e32(out + 16, m->sensor_kind);
    e32(out + 20, m->unit_code);
    e32(out + 24, m->quality_flags);
    e32(out + 28, m->reserved);
}

static void measurement_decode(const uint8_t in[32], pf4_r22_measurement_t *m) {
    memset(m, 0, sizeof(*m));
    m->captured_monotonic_ns = d64(in + 0);
    m->value_milli = (int64_t)d64(in + 8);
    m->sensor_kind = d32(in + 16);
    m->unit_code = d32(in + 20);
    m->quality_flags = d32(in + 24);
    m->reserved = d32(in + 28);
}

static int bytes_zero(const uint8_t *p, size_t n) {
    size_t i;
    for (i = 0; i < n; ++i) if (p[i] != 0u) return 0;
    return 1;
}

uint64_t pf4_r22_measurement_hash(const pf4_r22_measurement_t *m) {
    uint8_t b[32];
    uint64_t h = UINT64_C(1469598103934665603);
    size_t i;
    if (!m) return 0u;
    measurement_encode(b, m);
    for (i = 0; i < sizeof(b); ++i) {
        h ^= b[i];
        h *= UINT64_C(1099511628211);
    }
    return h ? h : UINT64_C(1);
}

static const char *ledger_path(void) {
#ifdef PF4_R21_HOST_TEST
    const char *p = getenv("PF4_R21_TEST_FILE");
    return (p && *p) ? p : NULL;
#else
    return PF4_R21_LEDGER_PATH;
#endif
}

static int valid_name(const char *s) {
    size_t n;
    if (!s) return 0;
    n = strnlen(s, PF4_R21_PATIENT_MAX);
    return n > 0 && n < PF4_R21_PATIENT_MAX;
}

static int read_full_at(int fd, uint8_t *buf, size_t n, off_t off) {
    size_t pos = 0;
    while (pos < n) {
        ssize_t r = pread(fd, buf + pos, n - pos, off + (off_t)pos);
        if (r < 0 && errno == EINTR) continue;
        if (r <= 0) { if (r == 0) errno = EIO; return -1; }
        pos += (size_t)r;
    }
    return 0;
}
static int write_full_at(int fd, const uint8_t *buf, size_t n, off_t off) {
    size_t pos = 0;
    while (pos < n) {
        ssize_t r = pwrite(fd, buf + pos, n - pos, off + (off_t)pos);
        if (r < 0 && errno == EINTR) continue;
        if (r <= 0) { if (r == 0) errno = EIO; return -1; }
        pos += (size_t)r;
    }
    return 0;
}

static int ensure_capacity(pf4_r21_ledger_t *l) {
    size_t next;
    pf4_r21_entry_t *p;
    if (l->entry_count < l->entry_capacity) return 0;
    if (l->entry_capacity >= PF4_R21_MAX_ACQUISITIONS) {
        errno = ENOSPC; return -1;
    }
    next = l->entry_capacity ? l->entry_capacity * 2u : 128u;
    if (next > PF4_R21_MAX_ACQUISITIONS) next = PF4_R21_MAX_ACQUISITIONS;
    p = realloc(l->entries, next * sizeof(*p));
    if (!p) { errno = ENOMEM; return -1; }
    l->entries = p;
    l->entry_capacity = next;
    return 0;
}

static pf4_r21_entry_t *find_entry(pf4_r21_ledger_t *l, uint64_t acquisition_id) {
    size_t lo = 0, hi = l->entry_count;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2u;
        uint64_t v = l->entries[mid].acquisition_id;
        if (v == acquisition_id) return &l->entries[mid];
        if (v < acquisition_id) lo = mid + 1u; else hi = mid;
    }
    return NULL;
}

static pf4_r21_entry_t *find_request(pf4_r21_ledger_t *l, uint64_t request_id) {
    size_t i;
    if (!request_id) return NULL;
    for (i = 0; i < l->entry_count; ++i)
        if (l->entries[i].request_id == request_id) return &l->entries[i];
    return NULL;
}

static int append_entry_sorted(pf4_r21_ledger_t *l,
                               uint64_t acquisition_id,
                               uint64_t request_id,
                               uint64_t session_id,
                               const char *patient,
                               uint64_t payload_hash,
                               const pf4_r22_measurement_t *measurement,
                               uint64_t sequence) {
    pf4_r21_entry_t *e;
    if (l->entry_count &&
        acquisition_id <= l->entries[l->entry_count - 1u].acquisition_id) {
        errno = EBADMSG; return -1;
    }
    if (find_request(l, request_id) != NULL) {
        errno = EBADMSG; return -1;
    }
    if (ensure_capacity(l) != 0) return -1;
    e = &l->entries[l->entry_count++];
    memset(e, 0, sizeof(*e));
    e->acquisition_id = acquisition_id;
    e->request_id = request_id;
    e->session_id = session_id;
    e->payload_hash = payload_hash;
    e->state_sequence = sequence;
    e->audit_sequence = sequence;
    memcpy(e->patient, patient, strnlen(patient, PF4_R21_PATIENT_MAX - 1u));
    if (measurement) e->measurement = *measurement;
    e->outcome = PF4_R21_OUTCOME_IN_PROGRESS;
    return 0;
}

static void encode_record(uint8_t out[PF4_R21_LEDGER_RECORD_SIZE],
                          uint64_t sequence,
                          uint32_t event,
                          uint32_t flags,
                          uint32_t writer_epoch,
                          uint32_t kernel_type,
                          uint32_t kernel_pid,
                          uint64_t request_id,
                          uint64_t acquisition_id,
                          uint64_t session_id,
                          uint64_t current_session,
                          const char *patient,
                          const uint8_t aux[32],
                          uint32_t previous_crc) {
    uint32_t crc;
    memset(out, 0, PF4_R21_LEDGER_RECORD_SIZE);
    memcpy(out, k_magic, sizeof(k_magic));
    e32(out + 8, PF4_R21_VERSION);
    e32(out + 12, PF4_R21_LEDGER_RECORD_SIZE);
    e64(out + 16, sequence);
    e32(out + 24, event);
    e32(out + 28, flags);
    e32(out + 32, writer_epoch);
    e32(out + 36, kernel_type);
    e32(out + 40, kernel_pid);
    e32(out + 44, 0u);
    e64(out + 48, request_id);
    e64(out + 56, acquisition_id);
    e64(out + 64, session_id);
    e64(out + 72, current_session);
    if (patient) memcpy(out + 80, patient, strnlen(patient, PF4_R21_PATIENT_MAX - 1u));
    if (aux) memcpy(out + 112, aux, 32u);
    e32(out + 144, previous_crc);
    crc = crc32_buf(out, 148u);
    e32(out + 148, crc);
    e32(out + 152, ~crc);
    e32(out + 156, PF4_R21_SENTINEL);
}

typedef struct {
    uint64_t sequence;
    uint32_t event;
    uint32_t flags;
    uint32_t writer_epoch;
    uint32_t kernel_type;
    uint32_t kernel_pid;
    uint64_t request_id;
    uint64_t acquisition_id;
    uint64_t session_id;
    uint64_t current_session;
    char patient[PF4_R21_PATIENT_MAX];
    uint8_t aux[32];
    uint32_t previous_crc;
    uint32_t crc;
} decoded_record_t;

static int decode_record(const uint8_t in[PF4_R21_LEDGER_RECORD_SIZE], decoded_record_t *r) {
    uint32_t crc;
    if (memcmp(in, k_magic, sizeof(k_magic)) != 0 ||
        d32(in + 8) != PF4_R21_VERSION ||
        d32(in + 12) != PF4_R21_LEDGER_RECORD_SIZE ||
        d32(in + 156) != PF4_R21_SENTINEL) {
        errno = EBADMSG; return -1;
    }
    crc = crc32_buf(in, 148u);
    if (d32(in + 148) != crc || d32(in + 152) != ~crc) {
        errno = EBADMSG; return -1;
    }
    memset(r, 0, sizeof(*r));
    r->sequence = d64(in + 16);
    r->event = d32(in + 24);
    r->flags = d32(in + 28);
    r->writer_epoch = d32(in + 32);
    r->kernel_type = d32(in + 36);
    r->kernel_pid = d32(in + 40);
    r->request_id = d64(in + 48);
    r->acquisition_id = d64(in + 56);
    r->session_id = d64(in + 64);
    r->current_session = d64(in + 72);
    memcpy(r->patient, in + 80, PF4_R21_PATIENT_MAX);
    memcpy(r->aux, in + 112, 32u);
    r->patient[PF4_R21_PATIENT_MAX - 1u] = '\0';
    r->previous_crc = d32(in + 144);
    r->crc = crc;
    return 0;
}

static int apply_decoded(pf4_r21_ledger_t *l, const decoded_record_t *r, int scanning) {
    pf4_r21_entry_t *e;
    pf4_r22_measurement_t measurement;
    uint32_t acquisition_epoch = (uint32_t)(r->acquisition_id >> 32);
    char current_patient[PF4_R21_PATIENT_MAX];

    if (r->writer_epoch == 0u) { errno = EBADMSG; return -1; }
    if (r->writer_epoch > l->max_seen_epoch) l->max_seen_epoch = r->writer_epoch;
    if (acquisition_epoch > l->max_seen_epoch) l->max_seen_epoch = acquisition_epoch;

    switch (r->event) {
    case PF4_R21_EVENT_GENESIS:
        if (r->sequence != 1u || r->acquisition_id || r->session_id || r->request_id ||
            r->flags || r->kernel_pid || r->kernel_type || r->current_session ||
            !bytes_zero(r->aux, 32u)) {
            errno = EBADMSG; return -1;
        }
        break;
    case PF4_R21_EVENT_SERVER_START:
        if (r->acquisition_id || r->session_id || r->request_id ||
            r->current_session || !bytes_zero(r->aux, 32u)) {
            errno = EBADMSG; return -1;
        }
        l->summary.server_starts++;
        break;
    case PF4_R21_EVENT_TRANSITION:
        if (!valid_name(r->patient) || r->session_id == 0u || r->acquisition_id ||
            r->request_id || r->current_session || !bytes_zero(r->aux, 32u) ||
            (uint32_t)(r->session_id >> 32) != r->writer_epoch) {
            errno = EBADMSG; return -1;
        }
        l->summary.transitions++;
        break;
    case PF4_R21_EVENT_BEGIN:
        measurement_decode(r->aux, &measurement);
        if (!valid_name(r->patient) || r->session_id == 0u || r->acquisition_id == 0u ||
            r->request_id == 0u || acquisition_epoch != r->writer_epoch ||
            (uint32_t)(r->session_id >> 32) != r->writer_epoch ||
            find_entry(l, r->acquisition_id) != NULL || find_request(l, r->request_id) != NULL ||
            ((r->current_session == 0u) != bytes_zero(r->aux, 32u)) ||
            (r->current_session != 0u &&
             pf4_r22_measurement_hash(&measurement) != r->current_session)) {
            errno = EBADMSG; return -1;
        }
        if (append_entry_sorted(l, r->acquisition_id, r->request_id, r->session_id,
                                r->patient, r->current_session,
                                r->current_session ? &measurement : NULL,
                                r->sequence) != 0) return -1;
        l->summary.begins++;
        break;
    case PF4_R21_EVENT_COMMIT:
        e = find_entry(l, r->acquisition_id);
        if (!e || e->outcome != PF4_R21_OUTCOME_IN_PROGRESS ||
            r->writer_epoch != acquisition_epoch || r->session_id != e->session_id ||
            r->request_id != e->request_id || strcmp(r->patient, e->patient) != 0 ||
            r->current_session != e->payload_hash ||
            (r->flags & ~PF4_R21_FLAG_LATE_PRESERVED) != 0u) {
            errno = EBADMSG; return -1;
        }
        if (e->payload_hash) {
            measurement_decode(r->aux, &measurement);
            if (memcmp(&measurement, &e->measurement, sizeof(measurement)) != 0) {
                errno = EBADMSG; return -1;
            }
        } else if (!bytes_zero(r->aux, 32u)) {
            errno = EBADMSG; return -1;
        }
        e->outcome = PF4_R21_OUTCOME_COMMITTED;
        e->flags = r->flags;
        e->state_sequence = r->sequence;
        e->audit_sequence = r->sequence;
        l->summary.commits++;
        if (r->flags & PF4_R21_FLAG_LATE_PRESERVED) l->summary.late_preserved++;
        break;
    case PF4_R21_EVENT_REACQUIRE:
        e = find_entry(l, r->acquisition_id);
        if (!e || e->outcome != PF4_R21_OUTCOME_IN_PROGRESS ||
            r->writer_epoch <= acquisition_epoch || r->session_id != e->session_id ||
            r->request_id != e->request_id || strcmp(r->patient, e->patient) != 0 ||
            r->current_session != e->payload_hash) {
            errno = EBADMSG; return -1;
        }
        if (e->payload_hash) {
            measurement_decode(r->aux, &measurement);
            if (memcmp(&measurement, &e->measurement, sizeof(measurement)) != 0) {
                errno = EBADMSG; return -1;
            }
        } else if (!bytes_zero(r->aux, 32u)) {
            errno = EBADMSG; return -1;
        }
        e->outcome = PF4_R21_OUTCOME_REACQUIRE_REQUIRED;
        e->state_sequence = r->sequence;
        e->audit_sequence = r->sequence;
        l->summary.reacquire_required++;
        break;
    case PF4_R21_EVENT_REFUSED_STALE:
        memset(current_patient, 0, sizeof(current_patient));
        memcpy(current_patient, r->aux, sizeof(current_patient));
        current_patient[PF4_R21_PATIENT_MAX - 1u] = '\0';
        if (!valid_name(r->patient) || !valid_name(current_patient) ||
            r->acquisition_id || r->request_id ||
            ((r->current_session == 0u && strcmp(current_patient, "NONE") != 0) ||
             (r->current_session != 0u &&
              (uint32_t)(r->current_session >> 32) != r->writer_epoch))) {
            errno = EBADMSG; return -1;
        }
        l->summary.refused_stale++;
        break;
    case PF4_R22_EVENT_REPLAY:
        e = find_request(l, r->request_id);
        measurement_decode(r->aux, &measurement);
        if (!e || r->acquisition_id != e->acquisition_id ||
            r->session_id != e->session_id || strcmp(r->patient, e->patient) != 0 ||
            r->current_session != e->payload_hash ||
            (r->flags != PF4_R22_FLAG_REPLAY_BEGIN &&
             r->flags != PF4_R22_FLAG_REPLAY_COMMIT)) {
            errno = EBADMSG; return -1;
        }
        if (e->payload_hash) {
            if (memcmp(&measurement, &e->measurement, sizeof(measurement)) != 0) {
                errno = EBADMSG; return -1;
            }
        } else if (!bytes_zero(r->aux, 32u)) {
            errno = EBADMSG; return -1;
        }
        if (e->replay_count == UINT32_MAX) { errno = EOVERFLOW; return -1; }
        e->replay_count++;
        e->audit_sequence = r->sequence;
        l->replay_events++;
        break;
    case PF4_R22_EVENT_IDEMPOTENCY_CONFLICT: {
        uint32_t mismatch = 0u;
        e = find_request(l, r->request_id);
        measurement_decode(r->aux, &measurement);
        if (!e || (r->flags & PF4_R22_CONFLICT_MASK) == 0u ||
            (r->flags & ~PF4_R22_CONFLICT_MASK) != 0u) {
            errno = EBADMSG; return -1;
        }
        if (strcmp(r->patient, e->patient) != 0) mismatch |= PF4_R22_FLAG_CONFLICT_PATIENT;
        if (r->session_id != e->session_id) mismatch |= PF4_R22_FLAG_CONFLICT_SESSION;
        if (r->acquisition_id != 0u &&
            r->acquisition_id != e->acquisition_id) mismatch |= PF4_R22_FLAG_CONFLICT_ACQUISITION;
        if (r->current_session != e->payload_hash ||
            (e->payload_hash ?
             memcmp(&measurement, &e->measurement, sizeof(measurement)) != 0 :
             !bytes_zero(r->aux, 32u))) mismatch |= PF4_R22_FLAG_CONFLICT_PAYLOAD;
        if (mismatch != r->flags) { errno = EBADMSG; return -1; }
        if (e->conflict_count == UINT32_MAX) { errno = EOVERFLOW; return -1; }
        e->conflict_count++;
        e->audit_sequence = r->sequence;
        l->conflict_events++;
        break;
    }
    default:
        errno = EBADMSG; return -1;
    }
    (void)scanning;
    return 0;
}

static int scan_open_fd(pf4_r21_ledger_t *l) {
    struct stat st;
    uint64_t i, records;
    uint32_t previous_crc = 0u;
    if (fstat(l->fd, &st) != 0) return -1;
    if (!S_ISREG(st.st_mode) || st.st_nlink != 1 || st.st_size <= 0 ||
        ((uint64_t)st.st_size % PF4_R21_LEDGER_RECORD_SIZE) != 0u) {
        errno = EBADMSG; return -1;
    }
    records = (uint64_t)st.st_size / PF4_R21_LEDGER_RECORD_SIZE;
    if (records == 0u || records > PF4_R21_MAX_RECORDS) { errno = EFBIG; return -1; }
    memset(&l->summary, 0, sizeof(l->summary));
    for (i = 0; i < records; ++i) {
        uint8_t buf[PF4_R21_LEDGER_RECORD_SIZE];
        decoded_record_t r;
        if (read_full_at(l->fd, buf, sizeof(buf), (off_t)(i * PF4_R21_LEDGER_RECORD_SIZE)) != 0 ||
            decode_record(buf, &r) != 0 || r.sequence != i + 1u ||
            r.previous_crc != previous_crc ||
            (i == 0u && r.event != PF4_R21_EVENT_GENESIS) ||
            (i != 0u && r.event == PF4_R21_EVENT_GENESIS) ||
            apply_decoded(l, &r, 1) != 0) {
            errno = EBADMSG; return -1;
        }
        previous_crc = r.crc;
    }
    l->record_count = records;
    l->next_sequence = records + 1u;
    l->previous_crc = previous_crc;
    l->summary.records = records;
    l->summary.max_sequence = records;
    l->summary.integrity_ok = 1u;
    return 0;
}

static int assert_identity_internal(pf4_r21_ledger_t *l) {
    struct stat fdst, pst;
    if (!l || l->fd < 0 || !l->path) { errno = EINVAL; return -1; }
    if (fstat(l->fd, &fdst) != 0 || lstat(l->path, &pst) != 0) return -1;
    if (!S_ISREG(fdst.st_mode) || !S_ISREG(pst.st_mode) || pst.st_nlink != 1 ||
        fdst.st_dev != l->dev || fdst.st_ino != l->ino ||
        pst.st_dev != l->dev || pst.st_ino != l->ino) {
        errno = ESTALE; return -1;
    }
    return 0;
}

int pf4_r21_ledger_assert_identity(pf4_r21_ledger_t *l) {
    if (!l || l->poisoned) { errno = EIO; return -1; }
    return assert_identity_internal(l);
}

static int append_record(pf4_r21_ledger_t *l,
                         uint32_t event, uint32_t flags,
                         uint32_t writer_epoch, uint32_t kernel_type, uint32_t kernel_pid,
                         uint64_t request_id, uint64_t acquisition_id,
                         uint64_t session_id, uint64_t current_session,
                         const char *patient, const uint8_t aux[32],
                         uint64_t *sequence_out) {
    uint8_t buf[PF4_R21_LEDGER_RECORD_SIZE], verify[PF4_R21_LEDGER_RECORD_SIZE];
    decoded_record_t decoded;
    off_t off;
    struct stat st;
    if (!l || l->poisoned || writer_epoch == 0u || l->record_count >= PF4_R21_MAX_RECORDS) {
        errno = l && l->record_count >= PF4_R21_MAX_RECORDS ? ENOSPC : EIO;
        return -1;
    }
    if (assert_identity_internal(l) != 0) { l->poisoned = 1; return -1; }
    encode_record(buf, l->next_sequence, event, flags, writer_epoch,
                  kernel_type, kernel_pid, request_id, acquisition_id,
                  session_id, current_session, patient, aux,
                  l->previous_crc);
    off = (off_t)(l->record_count * PF4_R21_LEDGER_RECORD_SIZE);
    if (write_full_at(l->fd, buf, sizeof(buf), off) != 0) { l->poisoned=1;return -1; }
    if(event==PF4_R21_EVENT_TRANSITION)r4_hook("C2",patient);
    if (fsync(l->fd) != 0 ||
        fstat(l->fd, &st) != 0 || st.st_size != off + (off_t)sizeof(buf) ||
        read_full_at(l->fd, verify, sizeof(verify), off) != 0 ||
        memcmp(buf, verify, sizeof(buf)) != 0 || decode_record(verify, &decoded) != 0 ||
        decoded.sequence != l->next_sequence || decoded.previous_crc != l->previous_crc) {
        l->poisoned = 1;
        if (errno == 0) errno = EIO;
        return -1;
    }
    if (apply_decoded(l, &decoded, 0) != 0) { l->poisoned = 1; return -1; }
    l->previous_crc = decoded.crc;
    l->record_count++;
    l->summary.records = l->record_count;
    l->summary.max_sequence = decoded.sequence;
    if (writer_epoch > l->max_seen_epoch) l->max_seen_epoch = writer_epoch;
    if (sequence_out) *sequence_out = decoded.sequence;
    l->next_sequence++;
    return 0;
}

int pf4_r21_ledger_provision(uint32_t genesis_epoch) {
    const char *p = ledger_path();
    uint8_t buf[PF4_R21_LEDGER_RECORD_SIZE], verify[PF4_R21_LEDGER_RECORD_SIZE];
    int fd, saved;
    struct stat st;
    if (!p || genesis_epoch == 0u) { errno = EINVAL; return -1; }
    fd = open(p, O_RDWR | O_CREAT | O_EXCL | O_NOFOLLOW, 0600);
    if (fd < 0) return -1;
    encode_record(buf, 1u, PF4_R21_EVENT_GENESIS, 0u, genesis_epoch,
                  0u, 0u, 0u, 0u, 0u, 0u, NULL, NULL, 0u);
    if (write_full_at(fd, buf, sizeof(buf), 0) != 0 || fsync(fd) != 0 ||
        fstat(fd, &st) != 0 || !S_ISREG(st.st_mode) || st.st_nlink != 1 ||
        st.st_size != (off_t)sizeof(buf) ||
        read_full_at(fd, verify, sizeof(verify), 0) != 0 ||
        memcmp(buf, verify, sizeof(buf)) != 0) {
        saved = errno ? errno : EIO; (void)close(fd); errno = saved; return -1;
    }
    if (close(fd) != 0) return -1;
    return 0;
}

int pf4_r21_ledger_open(pf4_r21_ledger_t **out) {
    const char *p = ledger_path();
    pf4_r21_ledger_t *l;
    struct stat st, pst;
    int saved;
    if (!out || !p) { errno = EINVAL; return -1; }
    *out = NULL;
    l = calloc(1, sizeof(*l));
    if (!l) return -1;
    l->fd = open(p, O_RDWR | O_NOFOLLOW | O_CLOEXEC);
    if (l->fd < 0) { saved = errno; free(l); errno = saved; return -1; }
    l->path = p;
    if (fstat(l->fd, &st) != 0 || lstat(p, &pst) != 0 || !S_ISREG(st.st_mode) ||
        !S_ISREG(pst.st_mode) || pst.st_nlink != 1 || st.st_dev != pst.st_dev ||
        st.st_ino != pst.st_ino) {
        saved = errno ? errno : ESTALE; (void)close(l->fd); free(l); errno = saved; return -1;
    }
    l->dev = st.st_dev; l->ino = st.st_ino;
    if (scan_open_fd(l) != 0) {
        saved = errno; (void)close(l->fd); free(l->entries); free(l); errno = saved; return -1;
    }
    *out = l;
    return 0;
}

int pf4_r21_ledger_validate(pf4_r21_summary_t *summary) {
    pf4_r21_ledger_t *l = NULL;
    int rc, saved;
    if (!summary) { errno = EINVAL; return -1; }
    rc = pf4_r21_ledger_open(&l);
    if (rc != 0) return -1;
    *summary = l->summary;
    saved = errno;
    pf4_r21_ledger_close(l);
    errno = saved;
    return 0;
}

int pf4_r21_ledger_bind_epoch(pf4_r21_ledger_t *l,
                              uint32_t current_epoch,
                              uint64_t *recovered_count,
                              uint64_t *last_sequence) {
    size_t i;
    uint64_t recovered = 0u, seq = 0u;
    if (!l || current_epoch == 0u || l->poisoned) { errno = EINVAL; return -1; }
    /* A freshly reserved server epoch MUST be newer than all durable clinical
     * history. If not, the epoch journal is stale relative to the ledger. */
    if (current_epoch <= l->max_seen_epoch) { errno = ESTALE; return -1; }
    l->current_epoch = current_epoch;
    for (i = 0; i < l->entry_count; ++i) {
        pf4_r21_entry_t *e = &l->entries[i];
        if (e->outcome == PF4_R21_OUTCOME_IN_PROGRESS) {
            uint32_t acquisition_epoch = (uint32_t)(e->acquisition_id >> 32);
            if (acquisition_epoch >= current_epoch) { errno = ESTALE; return -1; }
            uint8_t aux[32];
            measurement_encode(aux, e->payload_hash ? &e->measurement : NULL);
            if (append_record(l, PF4_R21_EVENT_REACQUIRE, 0u, current_epoch,
                              0u, 0u, e->request_id, e->acquisition_id,
                              e->session_id, e->payload_hash, e->patient, aux, &seq) != 0) return -1;
            recovered++;
        }
    }
    l->summary.current_epoch = current_epoch;
    if (recovered_count) *recovered_count = recovered;
    if (last_sequence) *last_sequence = seq;
    return 0;
}

int pf4_r21_ledger_append_server_start(pf4_r21_ledger_t *l,
                                       uint32_t current_epoch,
                                       uint64_t *sequence) {
    if (!l || l->current_epoch != current_epoch) { errno = EINVAL; return -1; }
    return append_record(l, PF4_R21_EVENT_SERVER_START, 0u, current_epoch,
                         0u, 0u, 0u, 0u, 0u, 0u, NULL, NULL, sequence);
}

int pf4_r21_ledger_append_transition(pf4_r21_ledger_t *l,
                                     uint32_t current_epoch,
                                     const char *patient,
                                     uint64_t session_id,
                                     uint32_t kernel_pid,
                                     uint32_t kernel_type,
                                     uint64_t *sequence) {
    if (!l || l->current_epoch != current_epoch || !valid_name(patient) || session_id == 0u ||
        (uint32_t)(session_id >> 32) != current_epoch) { errno = EINVAL; return -1; }
    return append_record(l, PF4_R21_EVENT_TRANSITION, 0u, current_epoch,
                         kernel_type, kernel_pid, 0u, 0u, session_id, 0u,
                         patient, NULL, sequence);
}

int pf4_r21_ledger_append_begin(pf4_r21_ledger_t *l,
                                uint32_t current_epoch,
                                const char *patient,
                                uint64_t session_id,
                                uint64_t acquisition_id,
                                uint64_t request_id,
                                uint32_t kernel_pid,
                                uint32_t kernel_type,
                                uint64_t *sequence) {
    uint8_t aux[32] = {0};
    if (!l || l->current_epoch != current_epoch || !valid_name(patient) ||
        !session_id || !acquisition_id || !request_id ||
        (uint32_t)(session_id >> 32) != current_epoch ||
        (uint32_t)(acquisition_id >> 32) != current_epoch) {
        errno = EINVAL; return -1;
    }
    return append_record(l, PF4_R21_EVENT_BEGIN, 0u, current_epoch,
                         kernel_type, kernel_pid, request_id, acquisition_id,
                         session_id, 0u, patient, aux, sequence);
}

int pf4_r22_ledger_append_begin(pf4_r21_ledger_t *l,
                                uint32_t current_epoch,
                                const char *patient,
                                uint64_t session_id,
                                uint64_t acquisition_id,
                                uint64_t request_id,
                                const pf4_r22_measurement_t *measurement,
                                uint32_t kernel_pid,
                                uint32_t kernel_type,
                                uint64_t *sequence) {
    uint8_t aux[32];
    uint64_t hash;
    if (!l || l->current_epoch != current_epoch || !valid_name(patient) ||
        !measurement || !session_id || !acquisition_id || !request_id ||
        measurement->reserved != 0u || measurement->sensor_kind == 0u ||
        measurement->unit_code == 0u ||
        (uint32_t)(session_id >> 32) != current_epoch ||
        (uint32_t)(acquisition_id >> 32) != current_epoch) {
        errno = EINVAL; return -1;
    }
    if (find_request(l, request_id) != NULL) { errno = EEXIST; return -1; }
    measurement_encode(aux, measurement);
    hash = pf4_r22_measurement_hash(measurement);
    return append_record(l, PF4_R21_EVENT_BEGIN, 0u, current_epoch,
                         kernel_type, kernel_pid, request_id, acquisition_id,
                         session_id, hash, patient, aux, sequence);
}

int pf4_r21_ledger_append_commit(pf4_r21_ledger_t *l,
                                 uint32_t current_epoch,
                                 uint64_t acquisition_id,
                                 uint32_t flags,
                                 uint32_t kernel_pid,
                                 uint32_t kernel_type,
                                 uint64_t *sequence) {
    pf4_r21_entry_t *e;
    if (!l || l->current_epoch != current_epoch || !acquisition_id ||
        (flags & ~PF4_R21_FLAG_LATE_PRESERVED) != 0u) { errno = EINVAL; return -1; }
    e = find_entry(l, acquisition_id);
    if (!e) { errno = ENOENT; return -1; }
    if (e->outcome != PF4_R21_OUTCOME_IN_PROGRESS) { errno = EALREADY; return -1; }
    {
        uint8_t aux[32];
        measurement_encode(aux, e->payload_hash ? &e->measurement : NULL);
        return append_record(l, PF4_R21_EVENT_COMMIT, flags, current_epoch,
                             kernel_type, kernel_pid, e->request_id, acquisition_id,
                             e->session_id, e->payload_hash, e->patient, aux, sequence);
    }
}

int pf4_r21_ledger_append_refused_stale(pf4_r21_ledger_t *l,
                                        uint32_t current_epoch,
                                        const char *bound_patient,
                                        uint64_t bound_session,
                                        const char *current_patient,
                                        uint64_t current_session,
                                        uint32_t kernel_pid,
                                        uint32_t kernel_type,
                                        uint64_t *sequence) {
    if (!l || l->current_epoch != current_epoch || !valid_name(bound_patient) ||
        !valid_name(current_patient) ||
        ((current_session == 0u && strcmp(current_patient, "NONE") != 0) ||
         (current_session != 0u && (uint32_t)(current_session >> 32) != current_epoch))) { errno = EINVAL; return -1; }
    {
        uint8_t aux[32] = {0};
        memcpy(aux, current_patient, strnlen(current_patient, 31u));
        return append_record(l, PF4_R21_EVENT_REFUSED_STALE, 0u, current_epoch,
                             kernel_type, kernel_pid, 0u, 0u, bound_session,
                             current_session, bound_patient, aux, sequence);
    }
}

int pf4_r21_ledger_summary(pf4_r21_ledger_t *l, pf4_r21_summary_t *summary) {
    size_t i; uint64_t in_progress = 0u;
    if (!l || !summary || l->poisoned || assert_identity_internal(l) != 0) return -1;
    *summary = l->summary;
    for (i = 0; i < l->entry_count; ++i)
        if (l->entries[i].outcome == PF4_R21_OUTCOME_IN_PROGRESS) in_progress++;
    summary->in_progress = in_progress;
    summary->current_epoch = l->current_epoch;
    summary->integrity_ok = 1u;
    return 0;
}

int pf4_r21_ledger_lookup(pf4_r21_ledger_t *l,
                          uint64_t acquisition_id,
                          pf4_r21_outcome_t *outcome) {
    pf4_r21_entry_t *e;
    if (!l || !outcome || !acquisition_id || l->poisoned || assert_identity_internal(l) != 0) return -1;
    e = find_entry(l, acquisition_id);
    if (!e) { errno = ENOENT; return -1; }
    memset(outcome, 0, sizeof(*outcome));
    outcome->acquisition_id = e->acquisition_id;
    outcome->request_id = e->request_id;
    outcome->session_id = e->session_id;
    outcome->last_sequence = e->state_sequence;
    memcpy(outcome->patient, e->patient, sizeof(outcome->patient));
    outcome->outcome = e->outcome;
    outcome->flags = e->flags;
    return 0;
}

int pf4_r22_ledger_lookup_request(pf4_r21_ledger_t *l,
                                  uint64_t request_id,
                                  pf4_r22_request_outcome_t *outcome) {
    pf4_r21_entry_t *e;
    if (!l || !outcome || !request_id || l->poisoned ||
        assert_identity_internal(l) != 0) return -1;
    e = find_request(l, request_id);
    if (!e) { errno = ENOENT; return -1; }
    memset(outcome, 0, sizeof(*outcome));
    outcome->acquisition_id = e->acquisition_id;
    outcome->request_id = e->request_id;
    outcome->session_id = e->session_id;
    outcome->payload_hash = e->payload_hash;
    outcome->state_sequence = e->state_sequence;
    outcome->audit_sequence = e->audit_sequence;
    memcpy(outcome->patient, e->patient, sizeof(outcome->patient));
    outcome->outcome = e->outcome;
    outcome->flags = e->flags;
    outcome->replay_count = e->replay_count;
    outcome->conflict_count = e->conflict_count;
    outcome->measurement = e->measurement;
    return 0;
}

int pf4_r22_ledger_append_replay(pf4_r21_ledger_t *l,
                                 uint32_t current_epoch,
                                 uint64_t request_id,
                                 uint64_t acquisition_id,
                                 uint64_t session_id,
                                 const char *patient,
                                 const pf4_r22_measurement_t *measurement,
                                 uint32_t replay_flag,
                                 uint32_t kernel_pid,
                                 uint32_t kernel_type,
                                 uint64_t *sequence) {
    pf4_r21_entry_t *e;
    uint8_t aux[32];
    uint64_t hash;
    if (!l || l->current_epoch != current_epoch || !request_id ||
        !acquisition_id || !session_id || !valid_name(patient) || !measurement ||
        (replay_flag != PF4_R22_FLAG_REPLAY_BEGIN &&
         replay_flag != PF4_R22_FLAG_REPLAY_COMMIT)) {
        errno = EINVAL; return -1;
    }
    e = find_request(l, request_id);
    if (!e) { errno = ENOENT; return -1; }
    measurement_encode(aux, measurement);
    hash = pf4_r22_measurement_hash(measurement);
    if (e->acquisition_id != acquisition_id || e->session_id != session_id ||
        strcmp(e->patient, patient) != 0 || e->payload_hash != hash ||
        memcmp(&e->measurement, measurement, sizeof(*measurement)) != 0) {
        errno = EEXIST; return -1;
    }
    return append_record(l, PF4_R22_EVENT_REPLAY, replay_flag, current_epoch,
                         kernel_type, kernel_pid, request_id, acquisition_id,
                         session_id, hash, patient, aux, sequence);
}

int pf4_r22_ledger_append_conflict(pf4_r21_ledger_t *l,
                                   uint32_t current_epoch,
                                   uint64_t request_id,
                                   uint64_t attempted_acquisition_id,
                                   uint64_t attempted_session_id,
                                   const char *attempted_patient,
                                   const pf4_r22_measurement_t *attempted_measurement,
                                   uint32_t conflict_flags,
                                   uint32_t kernel_pid,
                                   uint32_t kernel_type,
                                   uint64_t *sequence) {
    uint8_t aux[32];
    uint64_t hash;
    if (!l || l->current_epoch != current_epoch || !request_id ||
        !attempted_session_id || !valid_name(attempted_patient) ||
        !attempted_measurement ||
        (conflict_flags & PF4_R22_CONFLICT_MASK) == 0u ||
        (conflict_flags & ~PF4_R22_CONFLICT_MASK) != 0u) {
        errno = EINVAL; return -1;
    }
    if (!find_request(l, request_id)) { errno = ENOENT; return -1; }
    measurement_encode(aux, attempted_measurement);
    hash = pf4_r22_measurement_hash(attempted_measurement);
    return append_record(l, PF4_R22_EVENT_IDEMPOTENCY_CONFLICT, conflict_flags,
                         current_epoch, kernel_type, kernel_pid, request_id,
                         attempted_acquisition_id, attempted_session_id, hash,
                         attempted_patient, aux, sequence);
}

int pf4_r22_ledger_summary(pf4_r21_ledger_t *l,
                           pf4_r22_summary_t *summary) {
    size_t i;
    if (!l || !summary) { errno = EINVAL; return -1; }
    memset(summary, 0, sizeof(*summary));
    if (pf4_r21_ledger_summary(l, &summary->clinical) != 0) return -1;
    summary->replays = l->replay_events;
    summary->conflicts = l->conflict_events;
    for (i = 0; i < l->entry_count; ++i)
        if (l->entries[i].payload_hash != 0u) summary->idempotent_requests++;
    return 0;
}

void pf4_r21_ledger_close(pf4_r21_ledger_t *l) {
    if (!l) return;
    if (l->fd >= 0) (void)close(l->fd);
    free(l->entries);
    memset(l, 0, sizeof(*l));
    free(l);
}
