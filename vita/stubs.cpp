// Parts of the host layer that do not exist on the Vita yet.
#include "sysconfig.h"
#include "sysdeps.h"
#include "zfile.h"
#include "mp3decoder.h"

// FLAC tracks in CD images: "no decoder" is handled by the caller.
#define FLAC__NO_DLL
#include "FLAC/stream_decoder.h"
FLAC__StreamDecoder *FLAC__stream_decoder_new(void) { return NULL; }
void FLAC__stream_decoder_delete(FLAC__StreamDecoder *) {}
FLAC__bool FLAC__stream_decoder_set_md5_checking(FLAC__StreamDecoder *, FLAC__bool) { return false; }
FLAC__bool FLAC__stream_decoder_set_metadata_respond(FLAC__StreamDecoder *, FLAC__MetadataType) { return false; }
FLAC__bool FLAC__stream_decoder_process_until_end_of_metadata(FLAC__StreamDecoder *) { return false; }
FLAC__bool FLAC__stream_decoder_process_until_end_of_stream(FLAC__StreamDecoder *) { return false; }
FLAC__StreamDecoderInitStatus FLAC__stream_decoder_init_stream(
    FLAC__StreamDecoder *, FLAC__StreamDecoderReadCallback, FLAC__StreamDecoderSeekCallback,
    FLAC__StreamDecoderTellCallback, FLAC__StreamDecoderLengthCallback, FLAC__StreamDecoderEofCallback,
    FLAC__StreamDecoderWriteCallback, FLAC__StreamDecoderMetadataCallback, FLAC__StreamDecoderErrorCallback,
    void *) { return FLAC__STREAM_DECODER_INIT_STATUS_ERROR_OPENING_FILE; }

// CD images with MP3 tracks stay silent.
mp3decoder::mp3decoder() {}
mp3decoder::~mp3decoder() {}
uae_u8 *mp3decoder::get(struct zfile *, uae_u8 *, int) { return NULL; }
uae_u32 mp3decoder::getsize(struct zfile *) { return 0; }

void init_max_signals(void) {}

// Missing in newlib.
#include <errno.h>
#include <glob.h>
extern "C" {
void sync(void) {}
ssize_t readlink(const char *, char *, size_t) {
    errno = EINVAL;  // "not a link": the Vita has none
    return -1;
}
int glob(const char *, int, int (*)(const char *, int), glob_t *g) {
    g->gl_pathc = 0;
    g->gl_pathv = NULL;
    return -1;
}
void globfree(glob_t *) {}
}
