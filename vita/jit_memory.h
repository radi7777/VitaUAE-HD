// Memory access of JIT code on the Vita, where a user program cannot catch
// the access faults that other systems use to find I/O addresses.
#pragma once
#include "sysdeps.h"

// Per 64K bank: host address minus Amiga address, 0 if not plain memory.
// "address" is for code that needs a host address whatever is there: I/O below
// 16 MB falls back to the 24-bit area, anything else to a scratch area.
struct JitMap {
    uae_u32 read[65536], write[65536], address[65536];
};
extern JitMap jit_map;
void jit_map_bank(unsigned bank);
void jit_map_all(void);

enum { VITA_READ_B, VITA_READ_W, VITA_READ_L, VITA_WRITE_B, VITA_WRITE_W, VITA_WRITE_L, VITA_MEM_HELPERS };
extern void (*const vita_mem_helper[VITA_MEM_HELPERS])(void);
