/* Included AFTER the unchanged authority handler in the SAME translation unit.
 * Own attributes/mount/OCB allocator: control open never takes transition mutex.
 * One receiver, one live control OCB, one single-use SET by its opening PID/TID.
 * Other opens get EBUSY once received. Raw unauthorized traffic is not a bounded
 * DoS theorem. No alternate state, ledger, epoch, owner, or witness exists. */
#define PF5A_R2_CONTROL_PATH "/dev/patientfence-control"
static iofunc_attr_t g_r2_control_attr;
static iofunc_mount_t g_r2_control_mount;
static iofunc_funcs_t g_r2_control_mount_funcs;
static resmgr_connect_funcs_t g_r2_control_connect;
static resmgr_io_funcs_t g_r2_control_io;

static void pf_r2_priority(const char *event) {
    int policy;
    struct sched_param param;
    if (pthread_getschedparam(pthread_self(), &policy, &param) != 0) {
        fprintf(stderr, "PF5A_R2_PRIORITY=FAIL event=%s\n", event);
        exit(71);
    }
    printf("PF5A_R2_PRIORITY event=%s tid=%lu policy=%d queried_priority=%d\n",
           event, (unsigned long)pthread_self(), policy, param.sched_priority);
    fflush(stdout);
}
static int pf_r2_control_authorize(resmgr_context_t *ctp) {
    if (ctp->info.type_id != g_registrar_type ||
        secpol_check_permission(&ctp->info, g_server_type, g_set_patient_perm) != 0)
        return EPERM;
    return EOK;
}
static IOFUNC_OCB_T *pf_r2_control_calloc(resmgr_context_t *ctp, IOFUNC_ATTR_T *attr) {
    struct pf_f3b_ocb *ocb = calloc(1, sizeof(*ocb));
    (void)attr;
    if (ocb) {
        ocb->control_pid = ctp->info.pid;
        ocb->control_tid = ctp->info.tid;
    }
    return ocb;
}
static void pf_r2_control_free(IOFUNC_OCB_T *ocb) { free(ocb); }
static int pf_r2_control_open(resmgr_context_t *ctp, io_open_t *msg,
                               IOFUNC_ATTR_T *attr, void *extra) {
    int rc = pf_r2_control_authorize(ctp);
    if (rc != EOK) return rc;
    /* Only this dispatch's single receiver touches the control attr count. */
    if (attr->count != 0u) return EBUSY;
    return iofunc_open_default(ctp, msg, attr, extra);
}
static int pf_r2_control_devctl(resmgr_context_t *ctp, io_devctl_t *msg,
                                IOFUNC_OCB_T *base) {
    uint64_t entry_ns=0;
    int clock_status=r3_clock(&entry_ns);
    r3_begin(ctp,msg,entry_ns,clock_status);

    struct pf_f3b_ocb *ocb = (struct pf_f3b_ocb *)base;

    int rc = pf_r2_control_authorize(ctp);
    if (rc != EOK) return rc; /* Recheck ACTUAL kernel sender, even on shared fd. */
    if (msg->i.dcmd != PF_F3B_DCMD_SET_PATIENT) return ENOTSUP;
    if (ocb->control_pid != ctp->info.pid || ocb->control_tid != ctp->info.tid)
        return EPERM;
    if (ocb->control_consumed) return EALREADY;
    if(ctp->size<sizeof(msg->i)+sizeof(pf_f3b_set_patient_t))return EBADMSG;
    pf_f3b_set_patient_t checked;
    memcpy(&checked,_IO_INPUT_PAYLOAD(msg),sizeof(checked));checked.patient[sizeof(checked.patient)-1]='\0';
    if(checked.patient[0]=='\0')return EINVAL;
    ocb->control_consumed = 1;
    rc=r4_close();if(rc!=EOK)return rc;
    r4_hook("C1",checked.patient);
    printf("PF5A_R2_CONTROL_RECEIVED pid=%d client_tid=%d type=%u receiver_tid=%lu\n",
           (int)ctp->info.pid, (int)ctp->info.tid, ctp->info.type_id,
           (unsigned long)pthread_self());
    /* Priority is witnessed by the separate structural/kernel campaign. */
    /* Original state serialization, ownership checks, authorization and durable
     * handler; no authority update can precede successful persistence. */
    if (pthread_mutex_lock(&g_transition_mutex) != 0) return EBUSY;
    r3_mark(3);

    if (pf4_r20_owner_assert() != 0) {
        (void)pthread_mutex_unlock(&g_transition_mutex);
        return EIO;
    }
    rc = pf_io_devctl_serialized(ctp, msg, base);
    if (pf4_r20_owner_assert() != 0) rc = EIO;
    (void)pthread_mutex_unlock(&g_transition_mutex);
    printf("PF5A_R2_CONTROL_COMPLETE pid=%d rc=%d\n", (int)ctp->info.pid, rc);
    fflush(stdout);

    r3_end();
    return rc;
}
static void *pf_r2_control_receiver(void *arg) {
    dispatch_context_t *ctp = dispatch_context_alloc(arg);
    if (!ctp) { perror("control_context"); exit(72); }
    pf_r2_priority("CONTROL_BASE");
    for (;;) {
        dispatch_context_t *next = dispatch_block(ctp);
        if (!next) { perror("control_dispatch_block"); exit(73); }
        ctp = next;
        if (dispatch_handler(ctp) < 0) { perror("control_dispatch_handler"); exit(73); }
    }
    return NULL;
}
static int pf_r2_start_control(void) {
    const unsigned flags = _NTO_CHF_UNBLOCK | _NTO_CHF_DISCONNECT;
    dispatch_t *control;
    resmgr_attr_t options;
    pthread_t thread;
    bool perms_set = false;
    int channel = ChannelCreate(flags);
    int rc;
    if (channel < 0) return -1;
    control = dispatch_create_channel(channel, 0);
    if (!control) return -1;
    memset(&options, 0, sizeof(options));
    options.nparts_max = 1;
    options.msg_max_size = 2048;
    memset(&g_r2_control_mount_funcs, 0, sizeof(g_r2_control_mount_funcs));
    g_r2_control_mount_funcs.nfuncs = _IOFUNC_NFUNCS;
    g_r2_control_mount_funcs.ocb_calloc = pf_r2_control_calloc;
    g_r2_control_mount_funcs.ocb_free = pf_r2_control_free;
    if (iofunc_mount_init(&g_r2_control_mount, sizeof(g_r2_control_mount)) < 0) return -1;
    g_r2_control_mount.funcs = &g_r2_control_mount_funcs;
    iofunc_attr_init(&g_r2_control_attr, S_IFCHR | 0600, NULL, NULL);
    g_r2_control_attr.mount = &g_r2_control_mount;
    iofunc_func_init(_RESMGR_CONNECT_NFUNCS, &g_r2_control_connect,
                     _RESMGR_IO_NFUNCS, &g_r2_control_io);
    g_r2_control_connect.open = pf_r2_control_open;
    g_r2_control_io.devctl = pf_r2_control_devctl;
    if (secpol_resmgr_attach(NULL, control, &options, PF5A_R2_CONTROL_PATH,
                            _FTYPE_ANY, 0, &g_r2_control_connect, &g_r2_control_io,
                            &g_r2_control_attr, &perms_set) < 0) return -1;
    rc = pthread_create(&thread, NULL, pf_r2_control_receiver, control);
    if (rc != 0) { errno = rc; return -1; }
    printf("PF5A_R2_CONTROL_CONFIGURED pid=%d chid=%d flags=%u fixed_priority=%u workers=1 live_control_ocb_max=1 perms_set=%d\n",
           (int)getpid(), channel, flags, flags & _NTO_CHF_FIXED_PRIORITY, perms_set);
    fflush(stdout);
    return 0;
}
