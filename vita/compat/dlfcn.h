// No plugins on the Vita (the only user is the IPF decoder capsimg, which is
// not GPL compatible anyway).
#pragma once
#define RTLD_NOW 0
static inline void *dlopen(const char *, int) { return 0; }
static inline const char *dlerror(void) { return "not supported"; }
static inline void *dlsym(void *, const char *) { return 0; }
static inline int dlclose(void *) { return 0; }
