#ifndef PATIENTFENCE_PF4_R21_H
#define PATIENTFENCE_PF4_R21_H

#include <stdint.h>
#include <devctl.h>
#include "patientfence_f3b.h"
#include "pf4_r21_ledger.h"

#define PF4_R21_DCMD_SUMMARY __DIOF(_DCMD_MISC, PF_F3B_DCMD_BASE + 8, pf4_r21_summary_t)
#define PF4_R21_DCMD_LOOKUP  __DIOTF(_DCMD_MISC, PF_F3B_DCMD_BASE + 9, pf4_r21_outcome_t)

#endif
