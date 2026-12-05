// SPDX-License-Identifier: LGPL-2.1-or-later
#include "pc/pc_outpick.h"

pc_ext_t pc_outpick_now(const pc_outpick_t *s) { return s->n ? (pc_ext_t)s->order[s->n - 1] : PC_EXT_NONE; }

pc_ext_t pc_outpick_event(pc_outpick_t *s, pc_ext_t who, bool present)
{
    if (who != PC_EXT_BT && who != PC_EXT_USB) return pc_outpick_now(s);
    if (s->n > 2) s->n = 2;                                  /* a broken state: keep within the array */
    int at = -1;
    for (int i = 0; i < s->n; i++) if (s->order[i] == (uint8_t)who) at = i;
    if (at >= 0) {                                           /* out of the list (a repeated arrival is put back at the end) */
        for (int i = at; i + 1 < s->n; i++) s->order[i] = s->order[i + 1];
        s->n--;
    }
    if (present) s->order[s->n++] = (uint8_t)who;
    return pc_outpick_now(s);
}

bool pc_outpick_pause(pc_ext_t who, bool present, bool current) { return who == PC_EXT_USB && !present && current; }
