// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once
#include <stdint.h>
typedef struct { char py[8]; uint8_t zy[3]; uint8_t nzy; } pc_srch_syl_t;   /* toneless pinyin (ü = v); zhuyin symbol ids (index in the bopomofo order of pc_search.h) */
extern const uint16_t pc_srch_nsyl;
extern const pc_srch_syl_t pc_srch_syl[];
extern const uint16_t pc_srch_off[];     /* U+4E00..U+9FFF -> start in pc_srch_ids, 0 = no reading */
extern const uint16_t pc_srch_ids[];     /* syllable ids, bit 15 = last of the character */
#define PC_SRCH_LO 0x4E00u
#define PC_SRCH_HI 0x9FFFu
