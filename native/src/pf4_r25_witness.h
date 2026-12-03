#ifndef PF4_R25_WITNESS_H
#define PF4_R25_WITNESS_H
#include <stdint.h>
/* Scoped independent host-only witness. The server must fail closed if offline. */
int pf4_r25_witness_check(uint64_t existing_epoch);
int pf4_r25_witness_advance(uint64_t previous_epoch, uint64_t new_epoch);
#endif
