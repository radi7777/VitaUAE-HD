// Semaphores and threads of the emulator core (td-sdl/thread.h), directly on
// the kernel. The pthread library of the SDK is not used for them: its
// semaphores lost wake-ups and woke threads without reason when two cores were
// busy, which hung bsdsocket.library and corrupted the directory drives.
#include <psp2/kernel/threadmgr.h>
#include <vitasdk/utils.h>

#include "SDL_thread.h"
#include "vita_port.h"

static const int STACK = 256 * 1024;

static SceUID id(SDL_sem *sem) { return (SceUID)sem->sem; }

SDL_sem *SDL_CreateSemaphore(Uint32 initial_value) {
    SceUID uid = sceKernelCreateSema("uae_sem", 0, initial_value, 0x7fffffff, NULL);
    if (uid < 0) {
        printf("cannot create semaphore: %08x\n", uid);
        return NULL;
    }
    SDL_sem *sem = (SDL_sem *)malloc(sizeof *sem);
    if (sem) sem->sem = (sem_t)uid;
    else sceKernelDeleteSema(uid);
    return sem;
}

void SDL_DestroySemaphore(SDL_sem *sem) {
    if (!sem) return;
    sceKernelDeleteSema(id(sem));
    free(sem);
}

int SDL_SemTryWait(SDL_sem *sem) {
    if (!sem) return -1;
    if (sceKernelPollSema(id(sem), 1) < 0) return SDL_MUTEX_TIMEDOUT;
    __sync_synchronize();
    return 0;
}

int SDL_SemWait(SDL_sem *sem) {
    if (!sem) return -1;
    int r = sceKernelWaitSema(id(sem), 1, NULL);
    __sync_synchronize();
    return r < 0 ? -1 : 0;
}

int SDL_SemPost(SDL_sem *sem) {
    if (!sem) return -1;
    __sync_synchronize();  // what was written before must be visible to the woken thread
    return sceKernelSignalSema(id(sem), 1) < 0 ? -1 : 0;
}

Uint32 SDL_SemValue(SDL_sem *sem) {
    SceKernelSemaInfo info;
    info.size = sizeof info;
    return sem && sceKernelGetSemaInfo(id(sem), &info) >= 0 ? info.currentCount : 0;
}

struct Start {
    int (*func)(void *);
    void *data;
};

static int run(SceSize, void *arg) {
    Start s = *(Start *)arg;
    return s.func(s.data);
}

SDL_Thread *SDL_CreateThread(int (*fn)(void *), void *data) {
    SDL_Thread *t = (SDL_Thread *)calloc(1, sizeof *t);
    if (!t) return NULL;
    SceUID uid = sceKernelCreateThread("uae_thread", run, 0x10000100, STACK, 0, OTHER_CORES, NULL);
    Start s = { fn, data };
    t->threadid = uid;
    if (uid < 0 || sceKernelStartThread(uid, sizeof s, &s) < 0) {  // copies s to the new stack
        printf("cannot start thread: %08x\n", uid);
        if (uid >= 0) sceKernelDeleteThread(uid);
        free(t);
        return NULL;
    }
    return t;
}

void SDL_WaitThread(SDL_Thread *t, int *status) {
    if (!t) return;
    SceUID uid = t->threadid;
    int result = 0;
    sceKernelWaitThreadEnd(uid, &result, NULL);
    vitasdk_delete_thread_reent(uid);
    sceKernelDeleteThread(uid);
    if (status) *status = result;
    free(t);
}
