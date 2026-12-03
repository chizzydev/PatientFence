#define _QNX_SOURCE 1
#include <errno.h>
#include <ha/ham.h>
#include <inttypes.h>
#include <secpol/secpol.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
static void bad(const char *s){fprintf(stderr,"HAM_HELPER_FAIL step=%s errno=%d\n",s,errno);exit(2);}
static uint64_t stamp(void){uint64_t n=0;if(clock_gettime_ns(CLOCK_MONOTONIC,&n)<0)bad("clock");return n;}
static void event(const char *s,const char *e){printf("HAM_EVENT=%s entity=%s ns=%"PRIu64"\n",s,e,stamp());}
int main(int argc,char **argv){
 setvbuf(stdout,NULL,_IOLBF,0);if(argc<2)return 64;
 secpol_file_t *policy=secpol_open(NULL,0);if(!policy)bad("policy_open");
 uint32_t type=secpol_type_id();const char *name=secpol_get_type_name(policy,type);
 printf("HAM_HELPER_START pid=%d uid=%d euid=%d gid=%d egid=%d type_id=%u type=%s ns=%"PRIu64"\n",getpid(),getuid(),geteuid(),getgid(),getegid(),type,name?name:"UNKNOWN",stamp());secpol_close(policy);
 if(!strcmp(argv[1],"stop")){if(ham_stop())bad("stop");puts("HAM_HELPER_STOP=PASS");return 0;}
 if(argc!=3)return 64;
 if(ham_connect(0))bad("connect");
 ham_entity_t *e=NULL,*attached=NULL;ham_condition_t *c=NULL;ham_action_t *a=NULL;
 if(!strcmp(argv[1],"launch")){
  e=ham_entity(argv[2],0,0);if(!e)bad("placeholder");event("PLACEHOLDER_CREATED",argv[2]);
  c=ham_condition(e,CONDDEATH,"death",0);if(!c)bad("condition");event("CONDDEATH_CREATED",argv[2]);
  a=ham_action_restart(c,"restart","/proc/boot/pf5a_r3_server",0);if(!a)bad("restart_action");event("RESTART_ACTION_CREATED",argv[2]);
  event("PATIENTFENCE_LAUNCH_REQUESTED",argv[2]);
  attached=ham_attach(argv[2],0,0,"/proc/boot/pf5a_r3_server",0);if(!attached)bad("attach_launch");event("HAM_LAUNCH_API_RETURNED",argv[2]);
 }else if(!strcmp(argv[1],"query")){
  errno=0;e=ham_entity_handle(0,argv[2],0);int ee=errno;
  errno=0;c=ham_condition_handle(0,argv[2],"death",0);int ce=errno;
  errno=0;a=ham_action_handle(0,argv[2],"death","restart",0);int ae=errno;
  printf("HAM_QUERY entity=%s entity_present=%u entity_errno=%d condition_present=%u condition_errno=%d action_present=%u action_errno=%d ns=%"PRIu64"\n",argv[2],e!=NULL,ee,c!=NULL,ce,a!=NULL,ae,stamp());
 }else return 64;
 if(attached&&attached!=e&&ham_entity_handle_free(attached))bad("free_attached");
 if(a&&ham_action_handle_free(a))bad("free_action");
 if(c&&ham_condition_handle_free(c))bad("free_condition");
 if(e&&ham_entity_handle_free(e))bad("free_entity");
 if(ham_disconnect(0))bad("disconnect");
 printf("HAM_HELPER_EXIT=PASS ns=%"PRIu64"\n",stamp());return 0;
}
