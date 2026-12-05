// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once
/* Lyrics embedded in the audio file, for the lyrics page when there is no .lrc next to the song (the .lrc wins). Read only when the page loads a
 * track, never during the library scan. Sources, the first one with text wins:
 *   ID3v2 USLT (v2.2 ULT too; all four text encodings: ISO-8859-1, UTF-16 with BOM, UTF-16BE, UTF-8; language and content descriptor skipped),
 *   also inside the "id3 " / "ID3 " chunk of a WAV or AIFF;
 *   Vorbis comments LYRICS / UNSYNCEDLYRICS (FLAC, Ogg Vorbis, Opus);
 *   MP4 / M4A ilst '\251lyr' (UTF-8 data).
 * Streamed through a small buffer on the stack (no allocation); a big picture before the lyrics is skipped, not read. The text is not checked:
 * Vorbis and MP4 texts are copied as they are (pc_lrc_parse tells a non-UTF-8 one), ID3 texts are converted to UTF-8. */
#include <stddef.h>
#include "pc/pc_io.h"

#ifdef __cplusplus
extern "C" {
#endif
/* Writes the text, NUL-terminated and cut on a character boundary to fit cap, into out; returns its length, 0 when there are none
 * (or the file cannot be read). cap >= 1. */
size_t pc_lyrics_embedded(const pc_reader_t *r, char *out, size_t cap);
#ifdef __cplusplus
}
#endif
