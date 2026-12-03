/* Registrar-only R22 retry/audit operator view. */
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <devctl.h>
#include <secpol/secpol.h>
#include "patientfence_pf4_r22.h"

static int fail(const char *why,int code,int rc){
    printf("PF4_R22_OPERATOR=FAIL reason=%s rc=%d errno=%d\n",why,rc,errno);return code;
}
static const char *oname(uint32_t x){
    switch(x){case PF4_R21_OUTCOME_IN_PROGRESS:return "IN_PROGRESS";
    case PF4_R21_OUTCOME_COMMITTED:return "COMMITTED";
    case PF4_R21_OUTCOME_REACQUIRE_REQUIRED:return "REACQUIRE_REQUIRED";
    default:return "UNKNOWN";}
}
int main(int argc,char **argv){
    uint32_t reg=secpol_get_type_id(NULL,"registrar_t"),actual=secpol_type_id();
    int fd,rc; setvbuf(stdout,NULL,_IOLBF,0);
    if(reg==SECPOL_INVALID_TYPE||actual!=reg)return fail("NOT_REGISTRAR_T",3,0);
    fd=open(PF_F3B_PATH,O_RDWR);if(fd<0)return fail("OPEN",4,0);
    if(argc==2&&strcmp(argv[1],"summary")==0){
        pf4_r22_summary_t s;memset(&s,0,sizeof(s));rc=devctl(fd,PF4_R22_DCMD_SUMMARY,&s,sizeof(s),NULL);
        if(rc!=0){close(fd);return fail("SUMMARY",5,rc);}
        printf("PF4_R22_OPERATOR_SUMMARY=PASS type=%u integrity=%u epoch=%u records=%" PRIu64
               " begins=%" PRIu64 " committed=%" PRIu64 " refused=%" PRIu64
               " preserved=%" PRIu64 " reacquire=%" PRIu64 " in_progress=%" PRIu64
               " replays=%" PRIu64 " conflicts=%" PRIu64 " idempotent_requests=%" PRIu64
               " max_sequence=%" PRIu64 "\n",
               actual,s.clinical.integrity_ok,s.clinical.current_epoch,s.clinical.records,
               s.clinical.begins,s.clinical.commits,s.clinical.refused_stale,
               s.clinical.late_preserved,s.clinical.reacquire_required,s.clinical.in_progress,
               s.replays,s.conflicts,s.idempotent_requests,s.clinical.max_sequence);
        close(fd);return 0;
    }
    if(argc==3&&strcmp(argv[1],"request")==0){
        char *e=NULL;unsigned long long q;pf4_r22_request_outcome_t o;
        errno=0;q=strtoull(argv[2],&e,10);if(errno||!e||*e||q==0){close(fd);return fail("REQUEST_ID",2,0);}
        memset(&o,0,sizeof(o));o.request_id=(uint64_t)q;
        rc=devctl(fd,PF4_R22_DCMD_REQUEST_LOOKUP,&o,sizeof(o),NULL);
        if(rc!=0){close(fd);return fail("REQUEST_LOOKUP",6,rc);}
        printf("PF4_R22_OPERATOR_REQUEST=PASS type=%u request=%" PRIu64 " acquisition=%" PRIu64
               " patient=%s session=%" PRIu64 " outcome=%s payload_hash=%" PRIu64
               " replay_count=%u conflict_count=%u state_sequence=%" PRIu64
               " audit_sequence=%" PRIu64 " value_milli=%" PRId64
               " captured_ns=%" PRIu64 " sensor=%u unit=%u quality=%u\n",
               actual,o.request_id,o.acquisition_id,o.patient,o.session_id,oname(o.outcome),
               o.payload_hash,o.replay_count,o.conflict_count,o.state_sequence,o.audit_sequence,
               o.measurement.value_milli,o.measurement.captured_monotonic_ns,
               o.measurement.sensor_kind,o.measurement.unit_code,o.measurement.quality_flags);
        close(fd);return 0;
    }
    close(fd);return fail("USAGE",2,0);
}
