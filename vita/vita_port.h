// Vita services used from the emulator core.
#pragma once
#include <stdio.h>
#include <psp2/kernel/threadmgr.h>

// The emulation has a processor core to itself, so that its caches stay warm
// and no other thread interrupts it.
#define EMULATION_CORE SCE_KERNEL_CPU_MASK_USER_0
#define OTHER_CORES (SCE_KERNEL_CPU_MASK_USER_1 | SCE_KERNEL_CPU_MASK_USER_2)

void *vita_jit_alloc(int size);
void vita_jit_free(void);
void vita_jit_sync(void *start, void *stop);
// No JIT code may run between these two.
void vita_jit_sync_begin(void);
void vita_jit_sync_end(void);
void vita_jit_stats(FILE *f);
