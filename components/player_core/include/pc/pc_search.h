// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "pc/pc_library.h"
#ifdef __cplusplus
extern "C" {
#endif

/* Song search by T9 keypad (2026-12-06, an internal note).
 * A query is a list of tokens; each token is one key press that stands for a class of symbols ("any of abc", "any of ㄅㄆㄇㄈ") or, after
 * several presses of the same key (multi-tap), one exact symbol. A title matches when its text, read as letters (pinyin of the CJK characters, every
 * reading of a polyphone) or as zhuyin, contains the query as the full string (the query may stop inside the last syllable) or as the first
 * sounds of consecutive words. English letters and digits of a title match as themselves.
 * Symbols: 0..25 a..z, 26..35 0..9, 36..72 the 37 zhuyin symbols in the order ㄅㄆㄇㄈㄉㄊㄋㄌㄍㄎㄏㄐㄑㄒㄓㄔㄕㄖㄗㄘㄙㄧㄨㄩㄚㄛㄜㄝㄞㄟㄠㄡㄢㄣㄤㄥㄦ.
 * Letter keys 2..9 (abc def ghi jkl mno pqrs tuv wxyz) also match their own digit; ü is typed u or v. */
#define PC_SRCH_MAX 24                 /* tokens in a query */
#define PC_SRCH_SYM_ZY0 36
enum { PC_SK_LETTER = 0, PC_SK_ZHUYIN = 1, PC_SK_EXACT = 2 };
typedef struct { uint8_t kind, val; } pc_srch_tok_t;      /* LETTER: key 2..9; ZHUYIN: key 0..8; EXACT: a symbol */
typedef struct { pc_srch_tok_t t[PC_SRCH_MAX]; uint8_t n; } pc_srch_query_t;

/* 0 = no match, else 3 = starts at the beginning of the title, 2 = starts at a character / word start, 1 = anywhere inside */
int pc_search_tier(const pc_srch_query_t *q, const char *utf8);
/* the better of the title and the file name stem of path (after the last '/', before the last '.'); title and path may be NULL */
int pc_search_track(const pc_srch_query_t *q, const char *title, const char *path);

/* The search over a library. pc_search_filter keeps, of the candidates, those that match the query (the tracks [first, first + count) when in is NULL, else the n_in
 * track numbers in in, which must be in library order): out receives their track numbers in library order, tier their tier; out / tier need room for the candidate count.
 * Adding a key can only remove matches, so the UI feeds the previous result as the candidates and a key press after the first costs next to nothing; a backspace
 * filters again from the whole range. Matches the title and the file name stem. Returns the number kept. */
int pc_search_filter(const pc_library_t *lib, const pc_srch_query_t *q, const int32_t *in, int n_in, int32_t first, int32_t count, int32_t *out, uint8_t *tier);
/* display order: tier 3 first, then 2, then 1, library order inside a tier; writes n track numbers to ranked (not in place) */
void pc_search_rank(const int32_t *idx, const uint8_t *tier, int n, int32_t *ranked);

/* keypad helpers. layout: PC_SK_LETTER or PC_SK_ZHUYIN. Writes the exact symbols of a key in multi-tap order (letters of the key, then its digit; the
 * zhuyin keys have no digit) into out, returns the count (0 for a key that does not exist). Letter keys: 0 stands for the digits 0 and 1 (multi-tap 0, 1; as a class it matches both); 1 has no symbols (the page uses it as the layout switch). */
int  pc_search_cycle(int layout, int key, uint8_t out[10]);
/* UTF-8 text of a symbol (NUL terminated, up to 3 bytes + NUL); returns the byte length, 0 for a bad symbol */
int  pc_search_sym_utf8(uint8_t sym, char out[4]);
/* the keypad key (letter layout 2..9; 0 for the digits 0 and 1) a typed character belongs to; -1 when it is not on the keypad */
int  pc_search_letter_key(char c);

#ifdef __cplusplus
}
#endif
