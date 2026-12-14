// Hard disk image access with 64-bit offsets. Reads raw images and dynamic
// VHD files; a dynamic VHD only stores the 2 MB blocks that are in use.
#pragma once
#include <stddef.h>
#include <stdint.h>

struct BlockFile;

BlockFile *bf_open(const char *path, const char *mode);
int bf_close(BlockFile *f);
int bf_seek(BlockFile *f, int64_t offset, int whence);
int64_t bf_tell(BlockFile *f);
size_t bf_read(void *buf, size_t size, size_t count, BlockFile *f);
size_t bf_write(const void *buf, size_t size, size_t count, BlockFile *f);
