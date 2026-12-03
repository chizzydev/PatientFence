#ifndef PF4_R13_EPOCH_H
#define PF4_R13_EPOCH_H
#include <stdint.h>
/* The journal has one authorized writer. Never attach a server without
 * a successfully acknowledged, checked boot-epoch reservation. */
#define PF4_R13_EPOCH_PATH "/data/home/root/pf4_r13_boot_epoch.bin"
int pf4_r13_provision(uint64_t *epoch);
int pf4_r13_reserve(uint64_t *epoch);
int pf4_r13_inspect(uint64_t *epoch);
#endif
