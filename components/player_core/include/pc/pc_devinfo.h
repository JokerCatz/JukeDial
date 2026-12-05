// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
/* 裝置資訊頁 / Device info page (plan 2026-12-06-device-info): the pure parts, no UI (host-tested: test_devinfo). Raw values only: no thresholds,
 * no "low / enough / weak" verdicts anywhere, only unit conversion (byte sizes: pc_size.h). The headphone load comes from pc_cs_hpload_dc (1/8 ohm, DS 7.5.16) per channel. */
typedef enum { PC_HPL_OHM, PC_HPL_OPEN, PC_HPL_UNREAD, PC_HPL_FAIL } pc_hpl_kind_t;   /* OPEN = outside the chip's 8-1200 ohm range (an open output reads so too: not written as "not connected") */
typedef struct { pc_hpl_kind_t kind; uint16_t ohm_x8; } pc_hpl_ch_t;                  /* ohm_x8: 1/8 ohm, meaningful for PC_HPL_OHM only (0 otherwise) */

/* rc / ohm_x8 / flags as pc_cs_hpload_dc gave them: rc 0 -> OHM; rc PC_CS_ELOAD (-10) with flags & 0x10 (out of range) -> OPEN; ELOAD with flags & 0x40 (the detect said
 * unplugged) -> UNREAD; ELOAD with no flag at all (the block never answered: a timeout) and any other rc (EIO, ESTATE, ...) -> FAIL. */
pc_hpl_ch_t pc_hpl_classify(int rc, uint16_t ohm_x8, uint8_t flags);
/* The headphone-detect pin is not trusted (its polarity is a bring-up item): the original polarity first, the inverted one only when both channels came back UNREAD
 * (both said unplugged; a silent timeout is FAIL and never retried). */
bool pc_hpl_want_inverted(pc_hpl_ch_t l, pc_hpl_ch_t r);
/* exact to 1/8 ohm, trailing zeros of the fraction dropped: 143 -> "17.875 Ω", 132 -> "16.5 Ω", 136 -> "17 Ω" */
void pc_fmt_ohm_x8(char *b, size_t n, uint16_t ohm_x8);
