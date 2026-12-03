#define _POSIX_C_SOURCE 200809L
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <pthread.h>
#include <sched.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include "r4_protocol.h"
static void die(const char *s,int rc){fprintf(stderr,"R4_CLIENT_FAIL=%s rc=%d errno=%d\n",s,rc,errno);exit(2);}
static void need(int yes,const char *s){if(!yes)die(s,-1);}
static void wait_file(const char *path){
    for(unsigned i=0;access(path,F_OK)!=0;i++){
        struct timespec p={0,10000000};if(i>6000u)die("WAIT_TIMEOUT",0);
        while(nanosleep(&p,&p)!=0 && errno==EINTR){}
    }
}
static void make(pf4_r22_transaction_t *t,uint64_t id,const pf_f3b_binding_t *b){
    memset(t,0,sizeof(*t));t->request_id=id;t->expected_session_id=b->session_id;memcpy(t->patient,b->patient,sizeof(t->patient));
    t->measurement.captured_monotonic_ns=id*100u;t->measurement.value_milli=37000+(int64_t)(id%1000u);t->measurement.sensor_kind=1;t->measurement.unit_code=1;
}
static int call(int fd,int cmd,pf4_r22_transaction_t *t){return devctl(fd,cmd,t,sizeof(*t),NULL);}
static int same(const pf4_r22_transaction_t *t,const pf_f3b_binding_t *b){return !strcmp(t->patient,b->patient)&&t->result_session_id==b->session_id&&t->result_acquisition_id;}
static int open_binding(int *fd,pf_f3b_binding_t *b){
    *fd=open(PF_F3B_PATH,O_RDWR);if(*fd<0)die("OPEN",errno);memset(b,0,sizeof(*b));return devctl(*fd,PF_F3B_DCMD_GET_BINDING,b,sizeof(*b),NULL);
}
int main(int argc,char **argv){
    setvbuf(stdout,NULL,_IOLBF,0);if(argc<2)return 64;
    struct sched_param p={0};p.sched_priority=!strcmp(argv[1],"status")?20:10;
    need(pthread_setschedparam(pthread_self(),SCHED_RR,&p)==0,"PRIORITY");
    int fd,rc;pf_f3b_binding_t b;pf4_r22_transaction_t t,original;
    if(!strcmp(argv[1],"status")){
        fd=open(PF_F3B_PATH,O_RDWR);if(fd<0)die("STATUS_OPEN",errno);
        r4_status_t s={0};rc=devctl(fd,R4_STATUS,&s,sizeof(s),NULL);if(rc)die("STATUS",rc);
        printf("R4_STATUS gate=%" PRIu64 " state=%u context=%s session=%" PRIu64 " lock_free=%u\n",s.gate,(unsigned)(s.gate&3u),s.patient,s.session,s.lock_free);close(fd);return 0;
    }
    if(!strcmp(argv[1],"unassigned")||!strcmp(argv[1],"closed-poison")){
        int expected=!strcmp(argv[1],"unassigned")?PF_R4_ERR_UNASSIGNED:PF_R4_ERR_FENCE_CLOSED;
        rc=open_binding(&fd,&b);need(rc==expected,"CLOSED_OR_UNASSIGNED_BINDING");
        memset(&b,0,sizeof(b));rc=devctl(fd,PF_F3B_DCMD_BEGIN,&b,sizeof(b),NULL);need(rc==expected,"CLOSED_OR_UNASSIGNED_LEGACY_BEGIN");
        memset(&t,0,sizeof(t));if(argc!=3)return 64;t.request_id=strtoull(argv[2],NULL,10);if(!t.request_id)return 64;t.expected_session_id=1;strcpy(t.patient,"MAYA");t.measurement.sensor_kind=1;t.measurement.unit_code=1;
        need(call(fd,PF4_R22_DCMD_BEGIN_IDEMPOTENT,&t)==(expected==PF_R4_ERR_UNASSIGNED?expected:EIO),"UNASSIGNED_OR_POISONED_IDEMPOTENT_BEGIN");
        puts(expected==PF_R4_ERR_UNASSIGNED?"R4_CLIENT_PASS=RESTART_UNASSIGNED_BOTH_BEGIN_PATHS":"R4_CLIENT_PASS=POISONED_LEDGER_CLOSED");close(fd);return 0;
    }
    if(argc<3)return 64;
    uint64_t id=strtoull(argv[2],NULL,10);
    if(!strcmp(argv[1],"race")){
        if(argc!=4)return 64;
        unsigned n=(unsigned)strtoul(argv[3],NULL,10);
        for(unsigned i=0;i<n;i++){
            rc=open_binding(&fd,&b);
            if(rc==PF_R4_ERR_FENCE_CLOSED){printf("R4_RACE_REFUSED request=%" PRIu64 " phase=BINDING code=%d\n",id+i,rc);close(fd);continue;}
            if(rc)die("RACE_BINDING",rc);
            make(&t,id+i,&b);rc=call(fd,PF4_R22_DCMD_BEGIN_IDEMPOTENT,&t);
            if(rc==PF_R4_ERR_FENCE_CLOSED||rc==EACCES){printf("R4_RACE_REFUSED request=%" PRIu64 " phase=BEGIN code=%d\n",id+i,rc);close(fd);continue;}
            if(rc)die("RACE_BEGIN",rc);
            need(same(&t,&b),"RACE_IDENTITY");original=t;
            need(call(fd,PF4_R22_DCMD_COMMIT_IDEMPOTENT,&t)==0,"RACE_COMMIT");need(same(&t,&b)&&t.result_acquisition_id==original.result_acquisition_id,"RACE_COMMIT_IDENTITY");
            t=original;need(call(fd,PF4_R22_DCMD_BEGIN_IDEMPOTENT,&t)==0&&t.replayed,"RACE_REPLAY");
            t=original;t.measurement.value_milli++;need(call(fd,PF4_R22_DCMD_BEGIN_IDEMPOTENT,&t)==EEXIST,"RACE_CONFLICT");
            printf("R4_RACE_BOUND request=%" PRIu64 " acquisition=%" PRIu64 " patient=%s session=%" PRIu64 "\n",id+i,t.result_acquisition_id,t.patient,t.result_session_id);close(fd);
        }
        puts("R4_CLIENT_PASS=NATURAL_RACE");return 0;
    }
    rc=open_binding(&fd,&b);if(rc)die("BINDING",rc);make(&t,id,&b);
    if(!strcmp(argv[1],"probe")){
        if(argc!=4)return 64;
        printf("R4_PROBE_READY request=%" PRIu64 " patient=%s\n",id,b.patient);wait_file(argv[3]);
        need(call(fd,PF4_R22_DCMD_BEGIN_IDEMPOTENT,&t)==PF_R4_ERR_FENCE_CLOSED,"CLOSED_IDEMPOTENT_BEGIN");
        need(devctl(fd,PF_F3B_DCMD_BEGIN,&b,sizeof(b),NULL)==PF_R4_ERR_FENCE_CLOSED,"CLOSED_LEGACY_BEGIN");
        need(devctl(fd,PF_F3B_DCMD_GET_BINDING,&b,sizeof(b),NULL)==PF_R4_ERR_FENCE_CLOSED,"CLOSED_GET_BINDING");
        puts("R4_CLIENT_PASS=CLOSED_BOTH_FRESH_BEGIN_PATHS_AND_BINDING");close(fd);return 0;
    }
    need(call(fd,PF4_R22_DCMD_BEGIN_IDEMPOTENT,&t)==0,"BEGIN");need(same(&t,&b),"BEGIN_IDENTITY");original=t;
    printf("R4_BOUND request=%" PRIu64 " acquisition=%" PRIu64 " patient=%s session=%" PRIu64 "\n",id,t.result_acquisition_id,t.patient,t.result_session_id);
    if(!strcmp(argv[1],"begin-only")){close(fd);return 0;}
    if(!strcmp(argv[1],"prebound")){if(argc!=4)return 64;puts("R4_PREBOUND_READY");wait_file(argv[3]);}
    need(call(fd,PF4_R22_DCMD_COMMIT_IDEMPOTENT,&t)==0,"COMMIT");need(same(&t,&b)&&t.result_acquisition_id==original.result_acquisition_id,"COMMIT_IDENTITY");
    t=original;need(call(fd,PF4_R22_DCMD_BEGIN_IDEMPOTENT,&t)==0 && t.replayed,"REPLAY");need(same(&t,&b)&&t.result_acquisition_id==original.result_acquisition_id,"REPLAY_IDENTITY");
    t=original;t.measurement.value_milli++;need(call(fd,PF4_R22_DCMD_BEGIN_IDEMPOTENT,&t)==EEXIST,"CONFLICT");
    printf("R4_CLIENT_PASS=COMMIT_REPLAY_CONFLICT_PRESERVED request=%" PRIu64 " patient=%s session=%" PRIu64 " acquisition=%" PRIu64 "\n",id,b.patient,b.session_id,original.result_acquisition_id);close(fd);return 0;
}
