// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once
#include <stddef.h>
#include <stdint.h>
/* The one byte-size formatter (one function per job). Storage (card capacity / free, flash) is decimal, as the makers label it (PC_SI);
 * RAM is binary (PC_BIN). The unit is the largest whose 1 fits (up to TB, never below min_unit); the smallest unit shown (min_unit) is a whole number,
 * a larger one has one decimal below 100 and none from 100 up (99.96 rounds to "100"). Units are written "KB" / "MB" / "GB" / "TB" in both bases.
 *   PC_BIN, PC_SIZE_B:  512 -> "512 B", 240000 -> "234 KB", 12.3 * 2^20 -> "12.3 MB"
 *   PC_SI,  PC_SIZE_MB: 962000000 -> "962 MB", 3965190144 -> "4.0 GB", 125069950976 -> "125 GB", 0 -> "0 MB" (pc_fmt_size_label, the format flow) */
typedef enum { PC_SI = 1000, PC_BIN = 1024 } pc_size_base_t;
enum { PC_SIZE_B = 0, PC_SIZE_KB, PC_SIZE_MB, PC_SIZE_GB, PC_SIZE_TB };
void pc_fmt_size(char *b, size_t n, uint64_t bytes, pc_size_base_t base, int min_unit);
