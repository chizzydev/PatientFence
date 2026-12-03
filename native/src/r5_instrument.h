/* Fixed, single-control-writer records. No allocation/I/O in sample recording.
 * Trial IDs are UNTRUSTED measurement labels; never authorization inputs. */
#include <stdatomic.h>
#include <sys/trace.h>
#include "r3_protocol.h"
_Static_assert(R3_TRACE_EVENT<=_NTO_TRACE_USERLAST,"Trace marker range");
static r3_record_t r3_records[R3_CAPACITY];
static atomic_uint r3_complete[R3_CAPACITY];
static atomic_uint r3_errors, r3_trace_errors, r3_data_active;
static _Thread_local r3_record_t *r3_current;
static int r3_trace_on;
static void r3_mark_at(unsigned event, uint64_t now, int status) {
    int saved=errno;
    if (!r3_current) return;
    if (status != 0 || (r3_current->mask & (1u<<event))) atomic_fetch_add(&r3_errors,1u);
    r3_current->t[event]=now;
    r3_current->mask |= 1u<<event;
    if (r3_trace_on && TraceEvent(_NTO_TRACE_INSERTSUSEREVENT,R3_TRACE_EVENT,
                                  (int)r3_current->trial,(int)event)<0)
        atomic_fetch_add(&r3_trace_errors,1u);
    errno=saved;
}
static void r3_mark(unsigned event) {
    uint64_t now=0;
    int rc=r3_clock(&now);
    r3_mark_at(event,now,rc);
}
static void r3_begin(resmgr_context_t *ctp,io_devctl_t *msg,uint64_t t1,int clock_status) {
    pf_f3b_set_patient_t request;
    uint32_t id;
    r3_current=NULL;
    if (msg->i.dcmd!=PF_F3B_DCMD_SET_PATIENT || ctp->size < sizeof(msg->i)+sizeof(request)) return;
    memcpy(&request,_IO_INPUT_PAYLOAD(msg),sizeof(request));
    if (request.claimed_pid==0) return; /* R2 regression/setup, not a timed trial. */
    id=(uint32_t)request.claimed_pid;
    if (id>=R3_CAPACITY || r3_records[id].mask!=0u) {
        atomic_fetch_add(&r3_errors,1u); return;
    }
    r3_current=&r3_records[id];
    r3_current->trial=id;
    r3_current->server_pid=(uint32_t)getpid();
    r3_current->receiver_tid=(uint32_t)pthread_self();
    r3_current->client_pid=(uint32_t)ctp->info.pid;
    r3_current->client_tid=(uint32_t)ctp->info.tid;
    r3_current->data_active=atomic_load(&r3_data_active);
    r3_mark_at(1,t1,clock_status);
}
static int pf_r3_append_transition(pf4_r21_ledger_t *ledger,uint32_t epoch,
    const char *patient,uint64_t session,uint32_t pid,uint32_t type,uint64_t *sequence) {
    int rc;
    r3_mark(4);
    rc=pf4_r21_ledger_append_transition(ledger,epoch,patient,session,pid,type,sequence);
    r3_mark(5);
    if (r3_current && rc==0) r3_current->sequence=*sequence;
    return rc;
}
static void r3_identity(const char *patient,uint64_t session,uint64_t sequence) {
    if (!r3_current) return;
    memcpy(r3_current->patient,patient,sizeof(r3_current->patient));
    r3_current->session=session;
    if (r3_current->sequence!=sequence) atomic_fetch_add(&r3_errors,1u);
}
static void r3_end(void) {
    if (r3_current) atomic_store_explicit(&r3_complete[r3_current->trial],1u,memory_order_release);
    r3_current=NULL;
}
static int r3_query(resmgr_context_t *ctp,io_devctl_t *msg) {
    io_devctl_t *reply_msg=(io_devctl_t *)ctp->msg;
    r3_record_t input,*out=(r3_record_t *)_IO_OUTPUT_PAYLOAD(reply_msg);
    if (ctp->info.type_id!=g_registrar_type) return EPERM;
    if (ctp->size<sizeof(msg->i)+sizeof(input) || ctp->info.dstmsglen<(int)(sizeof(msg->o)+sizeof(input))) return EBADMSG;
    memcpy(&input,_IO_INPUT_PAYLOAD(msg),sizeof(input));
    if (input.trial==0 || input.trial>=R3_CAPACITY) return EINVAL;
    if (!atomic_load_explicit(&r3_complete[input.trial],memory_order_acquire)) return EAGAIN;
    *out=r3_records[input.trial];
    out->errors=atomic_load(&r3_errors);
    out->trace_errors=atomic_load(&r3_trace_errors);
    memset(&reply_msg->o,0,sizeof(reply_msg->o));
    reply_msg->o.nbytes=sizeof(*out);
    SETIOV(ctp->iov,&reply_msg->o,sizeof(reply_msg->o)+sizeof(*out));
    return _RESMGR_NPARTS(1);
}
