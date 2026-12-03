/* Included after original globals/authorization helpers. SC versioned gate is
 * eligibility only; patient/session remain under original transition mutex. */
static int r4_token_error(uint64_t token){return (token&3u)==R4_UNASSIGNED?PF_R4_ERR_UNASSIGNED:PF_R4_ERR_FENCE_CLOSED;}
static int r4_admit(uint64_t request,uint64_t acquisition,const char *patient,uint64_t session){
    uint64_t expected=r4_entry_token;
    r5_hook("Q2",request,acquisition);
    if((expected&3u)!=R4_ACTIVE || !atomic_compare_exchange_strong(&r4_gate,&expected,r4_entry_token)){
        r5_diag(stdout,"R4_REFUSED request=%llu acquisition=%llu entry=%llu current=%llu\n",(unsigned long long)request,(unsigned long long)acquisition,(unsigned long long)r4_entry_token,(unsigned long long)expected);
        return r4_token_error(r4_entry_token);
    }
    r5_audit_admitted=1;
    r5_hook("Q3",request,acquisition);
    /* B: immutable candidate identity under g_transition_mutex, before durable
     * BEGIN; R cannot invalidate an already admitted reservation. */
    r5_diag(stdout,"R4_ADMIT token=%llu request=%llu acquisition=%llu patient=%s session=%llu\n",(unsigned long long)r4_entry_token,(unsigned long long)request,(unsigned long long)acquisition,patient,(unsigned long long)session);
    return EOK;
}
static int r4_close(void){
    uint64_t old=atomic_load(&r4_gate);
    if(old>UINT64_MAX-8u){atomic_store(&r4_gate,(old&~UINT64_C(3))|R4_CLOSED);return EOVERFLOW;}
    uint64_t closed=((old&~UINT64_C(3))+4u)|R4_CLOSED;
    old=atomic_exchange(&r4_gate,closed); /* R: one writer, before mutex wait. */
    r3_mark(2);
    r5_diag(stdout,"R4_REVOKE old=%llu closed=%llu\n",(unsigned long long)old,(unsigned long long)closed);
    return EOK;
}
static void r4_activate(void){
    uint64_t token=(atomic_load(&r4_gate)&~UINT64_C(3))|R4_ACTIVE;
    atomic_store(&r4_gate,token); /* A: pair assigned, durability succeeded. */
    r3_mark(6);
    r5_diag(stdout,"R4_ACTIVATE token=%llu patient=%s session=%llu\n",(unsigned long long)token,g_current_patient,(unsigned long long)g_current_session);
}
static int r4_query(resmgr_context_t *ctp,io_devctl_t *msg){
    io_devctl_t *reply=(io_devctl_t*)ctp->msg;
    r4_status_t *out=(r4_status_t*)_IO_OUTPUT_PAYLOAD(reply);
    if(pf_r21_require_registrar(ctp,"R4_STATUS")!=EOK)return EPERM;
    if(ctp->info.dstmsglen<(int)(sizeof(msg->o)+sizeof(*out)))return EBADMSG;
    memset(out,0,sizeof(*out));out->gate=atomic_load(&r4_gate);out->session=g_current_session;out->lock_free=atomic_is_lock_free(&r4_gate);
    memcpy(out->patient,g_current_patient,sizeof(out->patient));
    memset(&reply->o,0,sizeof(reply->o));reply->o.nbytes=sizeof(*out);
    SETIOV(ctp->iov,&reply->o,sizeof(reply->o)+sizeof(*out));return _RESMGR_NPARTS(1);
}
static int r4_data_dispatch(dispatch_context_t *ctp){
    r4_dispatch_token=atomic_load(&r4_gate);
    atomic_fetch_add(&r3_data_active,1u);
    int rc=dispatch_handler(ctp);
    atomic_fetch_sub(&r3_data_active,1u);return rc;
}
