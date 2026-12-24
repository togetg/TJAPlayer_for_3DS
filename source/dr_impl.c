// MP3 / WAV / AIFF / FLAC デコーダ(dr_libs: https://github.com/mackron/dr_libs, Public Domain / MIT-0)
#define DR_MP3_IMPLEMENTATION
#define DR_MP3_NO_SIMD
#include "dr_mp3.h"

#define DR_WAV_IMPLEMENTATION
#define DR_WAV_NO_WCHAR
#include "dr_wav.h"

#define DR_FLAC_IMPLEMENTATION
#define DR_FLAC_NO_SIMD
#define DR_FLAC_NO_WCHAR
#include "dr_flac.h"
