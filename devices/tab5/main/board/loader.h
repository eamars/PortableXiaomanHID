#pragma once

#include "soc/lp_system_reg.h"
#include "soc/soc.h"

// The Tab5's loader (the Open Weapon Mount Computer's ADR-035, step 9: its devices/station/components/st_boot), a small
// program at the flash's end that loads an application from the card. Its bootloader starts it at the next restart when
// this word is kept in a register that outlives a restart. The word and the register must stay as they are there
#define LOADER_ASK_REG LP_SYSTEM_REG_LP_STORE13_REG
#define LOADER_ASK 0x4C4F4144

// The next restart opens the list of applications
static inline void loader_ask(void) {
    REG_WRITE(LOADER_ASK_REG, LOADER_ASK);
}
