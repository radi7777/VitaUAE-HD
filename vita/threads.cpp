// libco interface on top of real threads (only one ever runs), and the
// executable memory for the JIT.
#include <psp2/kernel/sysmem.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <stdint.h>
#include <stdlib.h>

#define LIBCO_C
#include "libco.h"
#include "vita_port.h"

struct Co {
    SceUID wake;
    SceUID thread;
    void (*entry)(void);
};

static Co main_co;
static Co *current;

static int co_thread(SceSize, void *arg) {
    Co *co = *(Co **)arg;
    sceKernelWaitSema(co->wake, 1, NULL);
    co->entry();
    return sceKernelExitDeleteThread(0);
}

extern "C" {

cothread_t co_active(void) {
    if (!current) {
        main_co.wake = sceKernelCreateSema("co_main", 0, 0, 1, NULL);
        current = &main_co;
    }
    return current;
}

cothread_t co_create(unsigned int size, void (*entry)(void)) {
    co_active();
    Co *co = new Co();
    co->entry = entry;
    co->wake = sceKernelCreateSema("co_emu", 0, 0, 1, NULL);
    co->thread = sceKernelCreateThread("uae", co_thread, 0x10000100, size, 0, EMULATION_CORE, NULL);
    if (co->wake < 0 || co->thread < 0) abort();
    sceKernelStartThread(co->thread, sizeof co, &co);
    return co;
}

// The emulator thread ends with the process.
void co_delete(cothread_t) {}

void co_switch(cothread_t handle) {
    Co *from = current;
    Co *to = (Co *)handle;
    if (from == to) return;
    current = to;
    sceKernelSignalSema(to->wake, 1);
    sceKernelWaitSema(from->wake, 1, NULL);
}

}  // extern "C"

static SceUID jit_block = -1;

void *vita_jit_alloc(int size) {
    const int mb = 1024 * 1024;
    void *base = NULL;
    jit_block = sceKernelAllocMemBlockForVM("uae_jit", (size + mb - 1) & ~(mb - 1));
    if (jit_block < 0 || sceKernelGetMemBlockBase(jit_block, &base) < 0) return NULL;
    if (sceKernelOpenVMDomain() < 0) {
        vita_jit_free();
        return NULL;
    }
    return base;
}

void vita_jit_free(void) {
    if (jit_block >= 0) sceKernelFreeMemBlock(jit_block);
    jit_block = -1;
}

static unsigned syncs, sync_us;

static void sync_range(uint8_t *start, uint8_t *stop) {
    const unsigned t = sceKernelGetProcessTimeLow();
    sceKernelSyncVMDomain(jit_block, start, stop - start);
    sync_us += sceKernelGetProcessTimeLow() - t;
    syncs++;
}

// Each call into the kernel costs several microseconds, about as much as
// syncing 1 KB. Between begin and end, patches close to each other are joined.
static bool joining;
static uint8_t *join_start, *join_stop;

void vita_jit_sync(void *start, void *stop) {
    uint8_t *a = (uint8_t *)start, *b = (uint8_t *)stop;
    if (!joining) {
        sync_range(a, b);
    } else if (join_start && a <= join_stop + 512 && b + 512 >= join_start) {
        if (a < join_start) join_start = a;
        if (b > join_stop) join_stop = b;
    } else {
        if (join_start) sync_range(join_start, join_stop);
        join_start = a;
        join_stop = b;
    }
}

void vita_jit_sync_begin(void) { joining = true; }

void vita_jit_sync_end(void) {
    if (join_start) sync_range(join_start, join_stop);
    join_start = join_stop = NULL;
    joining = false;
}

void vita_jit_stats(FILE *f) {
    if (syncs) fprintf(f, "  jit: %u syncs, %u ms\n", syncs, sync_us / 1000);
    syncs = sync_us = 0;
}
