/* R25A host-only independent epoch witness client: real QNX startup path.
 * No hidden bypass, no automatic enrolment, no PHI transmission.
 * Transport is trusted only within a strictly scoped VirtualBox host-only lab.
 * NOT TLS, hardware-backed monotonic storage, or intra-epoch ledger anchoring.
 */
#define _POSIX_C_SOURCE 200809L
#include "pf4_r25_witness.h"
#include <arpa/inet.h>
#include <errno.h>
#include <inttypes.h>
#include <netinet/in.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
#ifndef PF4_R25_WITNESS_IPV4
#include "pf4_r25_runtime_config.h"
#endif
#ifndef PF4_R25_WITNESS_IPV4
#error "R25 witness IPv4 must be supplied at build time, never default to localhost"
#endif
#ifndef PF4_R25_WITNESS_PORT
#error "R25 witness port must be supplied at build time"
#endif
#if PF4_R25_WITNESS_PORT < 1 || PF4_R25_WITNESS_PORT > 65535
#error "Invalid R25 witness port"
#endif

static int exchange(const char *request, const char *required_response) {
    int fd=-1, saved;
    struct sockaddr_in address;
    struct timeval tv;
    char response[96];
    size_t req_len=strlen(request), received=0;
    if(req_len==0u || req_len>90u) {errno=EINVAL;return -1;}
    fd=socket(AF_INET,SOCK_STREAM,0);
    if(fd<0)return -1;
    memset(&address,0,sizeof(address));
    address.sin_family=AF_INET;
    address.sin_port=htons((uint16_t)PF4_R25_WITNESS_PORT);
    if(inet_pton(AF_INET,PF4_R25_WITNESS_IPV4,&address.sin_addr)!=1) {errno=EINVAL;goto fail;}
    tv.tv_sec=3; tv.tv_usec=0;
    if(setsockopt(fd,SOL_SOCKET,SO_RCVTIMEO,&tv,sizeof(tv))!=0 ||
       setsockopt(fd,SOL_SOCKET,SO_SNDTIMEO,&tv,sizeof(tv))!=0)goto fail;
    if(connect(fd,(struct sockaddr*)&address,sizeof(address))!=0)goto fail;
    {size_t written=0;
    while(written<req_len) {
        ssize_t n=send(fd,request+written,req_len-written,0);
        if(n<0 && errno==EINTR)continue;
        if(n<=0) {errno=EIO;goto fail;}
        written+=(size_t)n;
    }}
    while(received<sizeof(response)-1u) {
        ssize_t n=recv(fd,response+received,1u,0);
        if(n<0&&errno==EINTR)continue;
        if(n<=0) {errno=EIO;goto fail;}
        if(response[received]=='\n') {received++;break;}
        received++;
    }
    response[received]='\0';
    if(received==0u||response[received-1u]!='\n'||strcmp(response,required_response)!=0){errno=ESTALE;goto fail;}
    if(close(fd)!=0)return -1;
    return 0;
fail:
    saved=errno; (void)close(fd); errno=saved;return -1;
}

int pf4_r25_witness_check(uint64_t existing_epoch) {
    char sendbuf[96], expected[96];
    if(existing_epoch==0u||existing_epoch>=UINT64_C(4294967295)){errno=EINVAL;return -1;}
    (void)snprintf(sendbuf,sizeof(sendbuf),"CHECK %" PRIu64 "\n",existing_epoch);
    (void)snprintf(expected,sizeof(expected),"OK %" PRIu64 "\n",existing_epoch);
    if(exchange(sendbuf,expected)!=0) {
        fprintf(stderr,"PF4_R25_WITNESS=DENY stage=PRE_RESERVATION local_epoch=%" PRIu64 " errno=%d\n",existing_epoch,errno);
        fflush(stderr); return -1;
    }
    printf("PF4_R25_WITNESS=PASS stage=PRE_RESERVATION epoch=%" PRIu64 "\n",existing_epoch);
    fflush(stdout);return 0;
}
int pf4_r25_witness_advance(uint64_t previous_epoch,uint64_t new_epoch) {
    char sendbuf[96],expected[96];
    if(new_epoch!=previous_epoch+1u||new_epoch>=UINT64_C(4294967295)){errno=EINVAL;return -1;}
    (void)snprintf(sendbuf,sizeof(sendbuf),"ADVANCE %" PRIu64 " %" PRIu64 "\n",previous_epoch,new_epoch);
    (void)snprintf(expected,sizeof(expected),"ADVANCED %" PRIu64 "\n",new_epoch);
    if(exchange(sendbuf,expected)!=0){
        fprintf(stderr,"PF4_R25_WITNESS=DENY stage=POST_FSYNC_ADVANCE requested_epoch=%" PRIu64 " errno=%d\n",new_epoch,errno);
        fflush(stderr);return -1;
    }
    printf("PF4_R25_WITNESS=PASS stage=POST_FSYNC_ADVANCE epoch=%" PRIu64 "\n",new_epoch);
    fflush(stdout);return 0;
}
