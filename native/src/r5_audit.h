#include <stdarg.h>
static _Thread_local int r5_audit_admitted;
#ifdef PF_R5_AUDIT
#define r5_diag fprintf
static _Thread_local uint64_t r5_audit_request;
static void r5_audit_entry(resmgr_context_t *ctp,io_devctl_t *msg){
    r5_audit_request=0;r5_audit_admitted=0;
    if(msg->i.dcmd!=PF4_R22_DCMD_BEGIN_IDEMPOTENT || ctp->size<sizeof(msg->i)+sizeof(pf4_r22_transaction_t))return;
    pf4_r22_transaction_t in;memcpy(&in,_IO_INPUT_PAYLOAD(msg),sizeof(in));r5_audit_request=in.request_id;
    fprintf(stdout,"R5_REQUEST request=%llu client_pid=%d client_tid=%d server_pid=%d server_tid=%lu entry_gate=%llu\n",(unsigned long long)in.request_id,(int)ctp->info.pid,ctp->info.tid,(int)getpid(),(unsigned long)pthread_self(),(unsigned long long)r4_entry_token);
}
static void r5_audit_exit(resmgr_context_t *ctp,IOFUNC_OCB_T *ocb,int rc){
    (void)ctp;
    if(r5_audit_request)fprintf(stdout,"R5_RESULT request=%llu rc=%d B=%d entry_gate=%llu patient=%s session=%llu acquisition=%llu\n",(unsigned long long)r5_audit_request,rc,r5_audit_admitted,(unsigned long long)r4_entry_token,ocb->acquisition_patient,(unsigned long long)ocb->acquisition_session,(unsigned long long)ocb->acquisition_id);
}
#else
static int r5_diag(FILE *stream,const char *fmt,...){(void)stream;(void)fmt;return 0;}
#define r5_audit_entry(ctp,msg) ((void)0)
#define r5_audit_exit(ctp,ocb,rc) ((void)0)
#endif
#ifdef PF_R5_EVIDENCE
static void r5_hook(const char *stage,uint64_t request,uint64_t acquisition){
    const char *selected=getenv("PF_R5_STAGE"),*target=getenv("PF_R5_REQUEST");
    if(!selected||!target||strcmp(selected,stage)||strtoull(target,NULL,10)!=request)return;
    fprintf(stdout,"R5_STAGE=%s request=%llu acquisition=%llu pid=%d tid=%lu token=%llu\n",stage,(unsigned long long)request,(unsigned long long)acquisition,(int)getpid(),(unsigned long)pthread_self(),(unsigned long long)r4_entry_token);
    for(unsigned i=0;access("/tmp/r5_release",F_OK)!=0;i++){
        struct timespec pause={0,100000000};if(i>=600u)exit(74);
        while(nanosleep(&pause,&pause)!=0 && errno==EINTR){}
    }
}
#else
#define r5_hook(stage,request,acquisition) ((void)0)
#endif
