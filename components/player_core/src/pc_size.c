// SPDX-License-Identifier: LGPL-2.1-or-later
#include "pc/pc_size.h"
#include <stdio.h>

void pc_fmt_size(char *b, size_t n, uint64_t bytes, pc_size_base_t base, int min_unit)
{
    if (!b || !n) return;
    static const char *const unit[] = { "B", "KB", "MB", "GB", "TB" };
    const uint64_t k = base == PC_SI ? 1000 : 1024;
    if (min_unit < PC_SIZE_B) min_unit = PC_SIZE_B;
    if (min_unit > PC_SIZE_TB) min_unit = PC_SIZE_TB;
    int u = 0;
    uint64_t div = 1;
    while (u < min_unit) { div *= k; u++; }
    while (u < PC_SIZE_TB && bytes >= div * k) { div *= k; u++; }
    if (u == min_unit) { snprintf(b, n, "%llu %s", (unsigned long long)((bytes + div / 2) / div), unit[u]); return; }   /* the smallest unit: whole (rounded; B is exact) */
    const uint64_t whole = bytes / div, rem = bytes % div;
    const uint64_t tenths = whole * 10 + (rem * 10 + div / 2) / div;   /* rem < 2^40: no overflow */
    if (tenths >= 1000) snprintf(b, n, "%llu %s", (unsigned long long)((bytes + div / 2) / div), unit[u]);   /* 100 and up: no decimal */
    else snprintf(b, n, "%llu.%llu %s", (unsigned long long)(tenths / 10), (unsigned long long)(tenths % 10), unit[u]);
}
