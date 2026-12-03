/* Explicit provisioning/inspection for BOTH boot epoch and clinical ledger.
 * Server startup never auto-creates either durable file. Provisioning may
 * resume only the safe half-complete state: epoch1 exists, ledger absent. */
#include "pf4_r13_epoch.h"
#include "pf4_r21_ledger.h"
#include <errno.h>
#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#ifndef PF4_HOST_TEST
#include <secpol/secpol.h>
#endif

static int print_fail(const char *mode,const char *why){
    fprintf(stderr,"PF4_R21_ADMIN=FAIL mode=%s reason=%s errno=%d\n",mode,why,errno);return 4;
}
int main(int argc,char **argv){
    uint64_t epoch=0; pf4_r21_summary_t s; int epoch_ok, ledger_ok;
    if(argc!=2){fprintf(stderr,"PF4_R21_ADMIN=FAIL reason=USAGE\n");return 2;}
#ifndef PF4_HOST_TEST
    { uint32_t type=secpol_type_id(); uint32_t expected=secpol_get_type_id(NULL,"patientfence_server_t");
      if(expected==SECPOL_INVALID_TYPE||type!=expected){fprintf(stderr,"PF4_R21_ADMIN=FAIL reason=TYPE type=%u\n",type);return 3;} }
#endif
    if(strcmp(argv[1],"inspect")==0){
        if(pf4_r13_inspect(&epoch)!=0)return print_fail("inspect","EPOCH");
        if(pf4_r21_ledger_validate(&s)!=0)return print_fail("inspect","LEDGER");
        printf("PF4_R21_ADMIN=PASS mode=inspect epoch=%" PRIu64 " ledger_records=%" PRIu64 " integrity=%u\n",epoch,s.records,s.integrity_ok);
        return 0;
    }
    if(strcmp(argv[1],"provision")!=0){fprintf(stderr,"PF4_R21_ADMIN=FAIL reason=MODE\n");return 2;}

    errno=0; epoch_ok=(pf4_r13_inspect(&epoch)==0);
    if(!epoch_ok){
        if(errno!=ENOENT)return print_fail("provision","EPOCH_INSPECT");
        if(pf4_r13_provision(&epoch)!=0)return print_fail("provision","EPOCH_CREATE");
    }
    if(epoch!=1u){errno=ESTALE;return print_fail("provision","EPOCH_NOT_GENESIS");}
    memset(&s,0,sizeof(s)); errno=0; ledger_ok=(pf4_r21_ledger_validate(&s)==0);
    if(ledger_ok){errno=EEXIST;return print_fail("provision","ALREADY_COMPLETE");}
    if(errno!=ENOENT)return print_fail("provision","LEDGER_INSPECT");
    if(pf4_r21_ledger_provision((uint32_t)epoch)!=0)return print_fail("provision","LEDGER_CREATE");
    if(pf4_r21_ledger_validate(&s)!=0||s.records!=1||s.integrity_ok!=1u)return print_fail("provision","LEDGER_VERIFY");
    printf("PF4_R21_ADMIN=PASS mode=provision epoch=%" PRIu64 " ledger_records=%" PRIu64 " genesis=BOUND\n",epoch,s.records);
    return 0;
}
