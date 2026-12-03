/* PatientFence PF-F4 R19 experimental dual-valid-slot startup journal.
 * Format: 2 slots x 64 bytes, checked CRC32 and ordinal consistency.
 * R19 provisioning writes two validated records (epoch1, virgin anchor epoch0).
 * Thereafter a damaged/torn record always fails closed; no older epoch fallback.
 * Deliberate safety/availability tradeoff; unchanged R13 is retained separately.
 * Provisioning is EXPLICIT and O_EXCL. Server startup never creates a journal.
 * Acknowledgment only follows fdatasync-equivalent fsync + readback + close.
 * Not rollback-resistant against hostile deletion, cloning, or disk rollback.
 * No multi-writer epoch reservation; resource manager uses single dispatch.
 */
#define _POSIX_C_SOURCE 200809L
#include "pf4_r13_epoch.h"
#include "pf4_r25_witness.h"
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

#define SLOT_SIZE 64u
#define FILE_SIZE 128u
#define EPOCH_LIMIT UINT64_C(0xfffffffe)
static const uint8_t kMagic[8] = {'P','F','4','R','1','1','E','P'};
static const uint64_t kXor = UINT64_C(0x9e3779b97f4a7c15);

static void e32(uint8_t *p,uint32_t v){for(unsigned i=0;i<4;i++)p[i]=(uint8_t)(v>>(8*i));}
static void e64(uint8_t *p,uint64_t v){for(unsigned i=0;i<8;i++)p[i]=(uint8_t)(v>>(8*i));}
static uint32_t d32(const uint8_t *p){uint32_t v=0;for(unsigned i=0;i<4;i++)v|=(uint32_t)p[i]<<(8*i);return v;}
static uint64_t d64(const uint8_t *p){uint64_t v=0;for(unsigned i=0;i<8;i++)v|=(uint64_t)p[i]<<(8*i);return v;}
static uint32_t crc(const uint8_t *p,size_t n){uint32_t x=UINT32_MAX;for(size_t i=0;i<n;i++){x^=p[i];for(int j=0;j<8;j++)x=(x>>1)^((x&1u)?UINT32_C(0xedb88320):0u);}return ~x;}
static void encode(uint8_t *p,uint64_t epoch,int slot){
    memset(p,0xa5,SLOT_SIZE);memcpy(p,kMagic,8);e32(p+8,1);e32(p+12,SLOT_SIZE);
    e64(p+16,epoch);e64(p+24,~epoch);e64(p+32,epoch^kXor);
    e32(p+40,(uint32_t)slot);e32(p+44,~(uint32_t)slot);
    e32(p+48,crc(p,48));e32(p+52,~d32(p+48));
}
static int decode(const uint8_t *p,int slot,uint64_t *epoch){
    if(memcmp(p,kMagic,8)||d32(p+8)!=1||d32(p+12)!=SLOT_SIZE || d32(p+40)!=(uint32_t)slot||d32(p+44)!=~(uint32_t)slot)return 0;
    uint64_t e=d64(p+16);
    if((e==0&&slot!=1)||e>EPOCH_LIMIT||d64(p+24)!=~e||d64(p+32)!=(e^kXor)||d32(p+48)!=crc(p,48)||d32(p+52)!=~d32(p+48))return 0;
    for(size_t i=56;i<SLOT_SIZE;i++)if(p[i]!=0xa5)return 0;
    *epoch=e;return 1;
}
static int write_at(int fd,const uint8_t *buf,size_t n,off_t off){
    size_t pos=0;while(pos<n){ssize_t done=pwrite(fd,buf+pos,n-pos,off+(off_t)pos);if(done<0&&errno==EINTR)continue;if(done<=0){if(done==0)errno=EIO;return -1;}pos+=(size_t)done;}return 0;
}
static int read_at(int fd,uint8_t *buf,size_t n,off_t off){
    size_t pos=0;while(pos<n){ssize_t done=pread(fd,buf+pos,n-pos,off+(off_t)pos);if(done<0&&errno==EINTR)continue;if(done<=0){if(done==0)errno=EIO;return -1;}pos+=(size_t)done;}return 0;
}
struct state{uint64_t epoch;int active;int valid;};
static int recover(int fd,struct state *s){
    struct stat st;uint8_t a[SLOT_SIZE],b[SLOT_SIZE];uint64_t ea=0,eb=0;
    if(fstat(fd,&st)!=0)return -1;
    if(!S_ISREG(st.st_mode)||st.st_size!=(off_t)FILE_SIZE){errno=EBADMSG;return -1;}
    if(read_at(fd,a,SLOT_SIZE,0)!=0||read_at(fd,b,SLOT_SIZE,SLOT_SIZE)!=0)return -1;
    int va=decode(a,0,&ea),vb=decode(b,1,&eb);
    /* R19 fail-closed derivative: BOTH authenticated slots must be valid.
     * Explicit provisioning writes epochs 1 and 0 (the latter is a valid
     * slot1-only virgin anchor). The first real server reserves epoch2.
     * A partial/torn or damaged acknowledged slot is never considered safe
     * just because the other slot has an older valid epoch. */
    if(!va||!vb||ea==eb||((ea>eb)?ea-eb:eb-ea)!=1u){errno=EBADMSG;return -1;}
    s->epoch=(!vb||(va&&ea>eb))?ea:eb;
    s->active=(!vb||(va&&ea>eb))?0:1;
    s->valid=va+vb;
    return 0;
}
static const char *path(void){
#ifdef PF4_HOST_TEST
    const char *p=getenv("PF4_R13_TEST_FILE");
    return p&&*p?p:NULL;
#else
    return PF4_R13_EPOCH_PATH;
#endif
}
int pf4_r13_inspect(uint64_t *epoch){
    if(!epoch||!path()){errno=EINVAL;return -1;}
    int fd=open(path(),O_RDONLY);if(fd<0)return -1;
    struct state s;int rc=recover(fd,&s);int saved=errno;
    if(close(fd)!=0&&rc==0){return -1;}
    if(rc!=0){errno=saved;return -1;}
    *epoch=s.epoch;return 0;
}
int pf4_r13_provision(uint64_t *epoch){
    if(!epoch||!path()){errno=EINVAL;return -1;}
    int fd=open(path(),O_RDWR|O_CREAT|O_EXCL,0600);
    if(fd<0)return -1;
    if(ftruncate(fd,(off_t)FILE_SIZE)!=0){(void)close(fd);return -1;}
    uint8_t a[SLOT_SIZE],b[SLOT_SIZE];encode(a,1,0);encode(b,0,1);
    /* fsync the complete two-slot structure before the provision succeeds;
     * otherwise later corruption of the last ACKed slot could masquerade
     * as the original one-valid-slot provision state. */
    if(write_at(fd,a,SLOT_SIZE,0)!=0||write_at(fd,b,SLOT_SIZE,SLOT_SIZE)!=0||fsync(fd)!=0){(void)close(fd);return -1;}
    struct state s;
    if(recover(fd,&s)!=0||s.epoch!=1||s.active!=0){(void)close(fd);errno=EBADMSG;return -1;}
    if(close(fd)!=0)return -1;
    *epoch=1;return 0;
}
int pf4_r13_reserve(uint64_t *epoch){
    if(!epoch||!path()){errno=EINVAL;return -1;}
    int fd=open(path(),O_RDWR);if(fd<0)return -1;
    struct state s;if(recover(fd,&s)!=0){int saved=errno;(void)close(fd);errno=saved;return -1;}
    if(s.epoch>=EPOCH_LIMIT){(void)close(fd);errno=EOVERFLOW;return -1;}
    /* Load-bearing witness guard: refuse before touching the local journal. */
    if(pf4_r25_witness_check(s.epoch)!=0){int e=errno;(void)close(fd);errno=e;return -1;}
    int target=1-s.active;uint64_t next=s.epoch+1;
    uint8_t rec[SLOT_SIZE];encode(rec,next,target);
    if(write_at(fd,rec,SLOT_SIZE,(off_t)(target*SLOT_SIZE))!=0||fsync(fd)!=0){int saved=errno;(void)close(fd);errno=saved;return -1;}
    struct state verified;
    if(recover(fd,&verified)!=0||verified.epoch!=next||verified.active!=target){(void)close(fd);errno=EBADMSG;return -1;}
    if(close(fd)!=0)return -1;
    /* Only AFTER local fsync, readback, and close. No endpoint until ACK. */
    if(pf4_r25_witness_advance(s.epoch,next)!=0)return -1;
    *epoch=next;return 0;
}
