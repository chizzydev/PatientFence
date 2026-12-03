#ifndef PF_R4_PROTOCOL_H
#define PF_R4_PROTOCOL_H
#include <stdint.h>
#include <devctl.h>
#include "patientfence_pf4_r22.h"
#define PF_R4_ERR_FENCE_CLOSED 0x5A04
#define PF_R4_ERR_UNASSIGNED 0x5A05
enum {R4_UNASSIGNED=0,R4_ACTIVE=1,R4_CLOSED=2};
typedef struct {uint64_t gate,session;uint32_t lock_free;char patient[32];} r4_status_t;
#define R4_STATUS __DIOF(_DCMD_MISC,PF_F3B_DCMD_BASE+31,r4_status_t)
#endif
