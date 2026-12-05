// SPDX-License-Identifier: LGPL-2.1-or-later
#include "pc/pc_volume.h"
#include <math.h>

int pc_volume_step_size(int setting)
{
    return setting < PC_VOL_STEP_MIN ? PC_VOL_STEP_MIN : setting > PC_VOL_STEP_MAX ? PC_VOL_STEP_MAX : setting;
}

int pc_volume_step(int vol, int detents, int max, int step)
{
    int v = vol + pc_volume_step_size(step) * detents;
    if (v < 0) v = 0;
    if (v > max) v = max;
    return v;
}

float pc_volume_gain(int vol)
{
    if (vol <= 0) return 0.0f;
    if (vol > 100) vol = 100;
    return powf(10.0f, (-60.0f + 0.6f * (float)vol) / 20.0f);
}
