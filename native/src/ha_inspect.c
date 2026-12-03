#define _QNX_SOURCE 1
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <secpol/secpol.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <devctl.h>
#include <sys/procfs.h>
#include <time.h>
#include <unistd.h>
int main(void){
 secpol_file_t *policy=secpol_open(NULL,0);if(!policy){perror("policy");return 2;}
 DIR *d=opendir("/proc");if(!d){perror("proc");return 2;}struct dirent *ent;
 while((ent=readdir(d))){char *end=NULL;long pid=strtol(ent->d_name,&end,10);if(!end||*end||pid<=0)continue;
  char path[80];(void)snprintf(path,sizeof(path),"/proc/%ld/ctl",pid);int fd=open(path,O_RDONLY);if(fd<0)continue;
  procfs_info p={0};int rc=devctl(fd,DCMD_PROC_INFO,&p,sizeof(p),NULL);close(fd);if(rc)continue;
  const char *type=secpol_get_type_name(policy,p.type_id);if(!type)type="UNKNOWN";
  if(strncmp(type,"patientfence_",13)!=0)continue;
  uint64_t ns=0;if(clock_gettime_ns(CLOCK_MONOTONIC,&ns)<0)return 2;
  printf("HA_NATIVE pid=%d parent=%d uid=%u euid=%u suid=%u gid=%u egid=%u sgid=%u type_id=%u type=%s user_ns=%"PRIu64" system_ns=%"PRIu64" observed_ns=%"PRIu64"\n",p.pid,p.parent,(unsigned)p.uid,(unsigned)p.euid,(unsigned)p.suid,(unsigned)p.gid,(unsigned)p.egid,(unsigned)p.sgid,p.type_id,type,p.utime,p.stime,ns);
 }closedir(d);secpol_close(policy);return 0;
}
