#ifndef PF4_R20_OWNER_H
#define PF4_R20_OWNER_H
#include <stdint.h>
/* Advisory local-filesystem process ownership guard. File is the EXISTING
 * acknowledged epoch journal: no O_CREAT, no external lock-file split race.
 * Acquire BEFORE reserve; retain descriptor for the entire server process.
 * Only cooperating PF4 R20 servers are covered; no distributed quorum claim.
 */
int pf4_r20_owner_acquire(const char *journal_path);
int pf4_r20_owner_assert(void);
void pf4_r20_owner_release(void);
#endif
