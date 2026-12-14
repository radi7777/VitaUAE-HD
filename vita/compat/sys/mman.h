// Only enough for code that frees or probes mappings; nothing is ever mapped.
#pragma once
#include <sys/types.h>
#define PROT_READ 1
#define PROT_WRITE 2
#define MAP_PRIVATE 2
#define MAP_ANONYMOUS 0x20
#define MAP_FIXED 0x10
#define MAP_FAILED ((void *)-1)
static inline void *mmap(void *, size_t, int, int, int, off_t) { return MAP_FAILED; }
static inline int munmap(void *, size_t) { return 0; }
