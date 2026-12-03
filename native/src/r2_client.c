/* Real devctl clients; no product-state model and no latency measurements. */
#define _POSIX_C_SOURCE 200809L
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <pthread.h>
#include <sched.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <devctl.h>
#include <secpol/secpol.h>
#include "patientfence_f3b.h"

static int check(int ok, const char *why) {
    printf("PF5A_R2_CLIENT_CHECK=%s reason=%s\n", ok ? "PASS" : "FAIL", why);
    return ok ? 0 : 1;
}
int main(int argc, char **argv) {
    int fd, rc;
    const char *mode;
    sigset_t mask;
    struct timespec timeout = {90, 0};
    pf_f3b_binding_t initial, after;
    pf_f3b_set_patient_t request;
    setvbuf(stdout, NULL, _IOLBF, 0);
    if (argc < 2) return 2;
    mode = argv[1];
    if (!strcmp(mode,"switch") || !strcmp(mode,"switch-held")) {
        struct sched_param parameter = {0};
        int policy;
        parameter.sched_priority = 20;
        if (pthread_setschedparam(pthread_self(), SCHED_RR, &parameter) != 0 ||
            pthread_getschedparam(pthread_self(), &policy, &parameter) != 0) return 3;
        printf("PF5A_R2_REGISTRAR policy=%d priority=%d pid=%d type=%u\n",
               policy, parameter.sched_priority, (int)getpid(), secpol_type_id());
    }
    if (!strcmp(mode,"hold-read") || !strcmp(mode,"switch-held")) {
        if (sigemptyset(&mask) || sigaddset(&mask,SIGUSR1) || sigprocmask(SIG_BLOCK,&mask,NULL)) return 4;
    }
    fd = open(!strcmp(mode,"legacy") || !strcmp(mode,"binding") ||
              !strcmp(mode,"hold-read") ? PF_F3B_PATH : "/dev/patientfence-control", O_RDWR);
    if (!strcmp(mode,"deny-open")) return check(fd < 0 && errno == EPERM,"METER_CONTROL_OPEN_DENIED");
    if (fd < 0) { perror("open"); return 5; }
    if (!strcmp(mode,"deny-acquisition")) {
        memset(&after,0,sizeof(after));
        rc=devctl(fd,PF_F3B_DCMD_BEGIN,&after,sizeof(after),NULL);
        close(fd);
        return check(rc==ENOTSUP,"CONTROL_BEGIN_DENIED");
    }
    if (!strcmp(mode,"binding") || !strcmp(mode,"hold-read")) {
        memset(&initial,0,sizeof(initial));
        rc=devctl(fd,PF_F3B_DCMD_GET_BINDING,&initial,sizeof(initial),NULL);
        if (rc != 0) return 6;
        if (!strcmp(mode,"hold-read")) {
            printf("PF5A_R2_READY pid=%d type=%u patient=%s session=%" PRIu64 "\n",
                   (int)getpid(),secpol_type_id(),initial.patient,initial.session_id);
            if (sigtimedwait(&mask,NULL,&timeout)!=SIGUSR1) return 7;
            memset(&after,0,sizeof(after));
            rc=devctl(fd,PF_F3B_DCMD_GET_BINDING,&after,sizeof(after),NULL);
            if(rc==0x5A04){printf("PF5A_R4_REVOKED_CONTEXT_REFUSED patient=%s session=%" PRIu64 "\n",initial.patient,initial.session_id);close(fd);return 0;}
            if (rc!=0 || strcmp(initial.patient,after.patient) || initial.session_id!=after.session_id) return 8;
            printf("PF5A_R2_OLD_BINDING_PRESERVED patient=%s session=%" PRIu64 "\n", after.patient,after.session_id);
        } else {
            printf("PF5A_R2_BINDING patient=%s session=%" PRIu64 "\n",initial.patient,initial.session_id);
        }
        close(fd); return 0;
    }
    if (argc != 3) return 2;
    if (!strcmp(mode,"switch-held")) {
        printf("PF5A_R2_CONTROL_READY pid=%d\n",(int)getpid());
        if (sigtimedwait(&mask,NULL,&timeout)!=SIGUSR1) return 9;
    }
    memset(&request,0,sizeof(request));
    snprintf(request.patient,sizeof(request.patient),"%s",argv[2]);
    rc=devctl(fd,PF_F3B_DCMD_SET_PATIENT,&request,sizeof(request),NULL);
    printf("PF5A_R2_SWITCH_REPLY patient=%s rc=%d\n",request.patient,rc);
    if (!strcmp(mode,"legacy")) { close(fd); return check(rc==ENOTSUP,"LEGACY_SET_DENIED"); }
    if (rc != 0) return 10;
    rc=devctl(fd,PF_F3B_DCMD_SET_PATIENT,&request,sizeof(request),NULL);
    close(fd);
    return check(rc==EALREADY,"CONTROL_SINGLE_USE_ENFORCED");
}
