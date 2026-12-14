// Force-included into every file: small gaps between newlib and glibc.
#pragma once
#include <limits.h>
#include <ctype.h>
#ifndef PATH_MAX
#define PATH_MAX 1024
#endif
#define VITA_DATA_DIR "ux0:data/uae4arm"
#define stat64 stat
#define fstat64 fstat
#define ftello64 ftello
#define fseeko64 fseeko
