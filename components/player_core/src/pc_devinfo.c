// SPDX-License-Identifier: LGPL-2.1-or-later
#include "pc/pc_devinfo.h"
#include "pc/pc_cs43131.h"
#include <stdio.h>

pc_hpl_ch_t pc_hpl_classify(int rc, uint16_t ohm_x8, uint8_t flags)
{
    if (rc == PC_CS_OK) return (pc_hpl_ch_t){ PC_HPL_OHM, ohm_x8 };
    if (rc == PC_CS_ELOAD && (flags & 0x10)) return (pc_hpl_ch_t){ PC_HPL_OPEN, 0 };   /* out of the 8-1200 ohm range: an open output reads so too (board 2026-12-06) */
    if (rc == PC_CS_ELOAD && (flags & 0x40)) return (pc_hpl_ch_t){ PC_HPL_UNREAD, 0 };   /* the detect said unplugged: the inverted polarity may still read it */
    return (pc_hpl_ch_t){ PC_HPL_FAIL, 0 };   /* EIO / ESTATE / no DC result (0x80) / no answer at all (flags 0: a timeout, not a polarity matter): no value to show */
}

bool pc_hpl_want_inverted(pc_hpl_ch_t l, pc_hpl_ch_t r) { return l.kind == PC_HPL_UNREAD && r.kind == PC_HPL_UNREAD; }

void pc_fmt_ohm_x8(char *b, size_t n, uint16_t ohm_x8)
{
    if (!b || !n) return;
    unsigned frac = (ohm_x8 & 7u) * 125u;   /* thousandths: 1/8 = .125 exactly */
    if (!frac) { snprintf(b, n, "%u Ω", (unsigned)(ohm_x8 >> 3)); return; }
    int digits = 3;
    while (frac % 10 == 0) { frac /= 10; digits--; }   /* .500 -> .5, .250 -> .25 */
    snprintf(b, n, "%u.%0*u Ω", (unsigned)(ohm_x8 >> 3), digits, frac);
}
