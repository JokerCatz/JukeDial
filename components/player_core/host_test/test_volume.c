// SPDX-License-Identifier: LGPL-2.1-or-later
#include "pc/pc_volume.h"
#include "pc_test.h"

static void test_volume_step(void)
{
    CHECK_EQ_INT(PC_VOL_DEFAULT, 40);
    CHECK_EQ_INT(pc_volume_step(40, 1, 100, 2), 42);
    CHECK_EQ_INT(pc_volume_step(99, 1, 100, 2), 100);
    CHECK_EQ_INT(pc_volume_step(1, -1, 100, 2), 0);
    CHECK_EQ_INT(pc_volume_step(79, 3, 80, 2), 80);
}

/* vol_step: 1..5 per detent, default 1; the setting as read is clamped to 1..5 */
static void test_volume_step_setting(void)
{
    CHECK_EQ_INT(PC_VOL_STEP_DEFAULT, 1);
    for (int s = 1; s <= 5; s++) {
        CHECK_EQ_INT(pc_volume_step_size(s), s);
        CHECK_EQ_INT(pc_volume_step(40, 1, 100, s), 40 + s);
        CHECK_EQ_INT(pc_volume_step(40, -2, 100, s), 40 - 2 * s);
        CHECK_EQ_INT(pc_volume_step(98, 1, 100, s), s <= 2 ? 98 + s : 100);   /* stops at 100 */
        CHECK_EQ_INT(pc_volume_step(58, 1, 60, s), s <= 2 ? 58 + s : 60);     /* stops at volume_max */
        CHECK_EQ_INT(pc_volume_step(2, -1, 100, s), s <= 2 ? 2 - s : 0);      /* stops at 0 */
    }
    CHECK_EQ_INT(pc_volume_step(8, 1, 100, 1), 9);                            /* 8 -> 9 -> 10: no jump */
    CHECK_EQ_INT(pc_volume_step_size(0), 1);
    CHECK_EQ_INT(pc_volume_step_size(-7), 1);
    CHECK_EQ_INT(pc_volume_step_size(6), 5);
    CHECK_EQ_INT(pc_volume_step_size(100), 5);
    CHECK_EQ_INT(pc_volume_step(40, 1, 100, 0), 41);                          /* a bad value steps by 1 */
    CHECK_EQ_INT(pc_volume_step(40, 1, 100, 9), 45);                          /* ... or by 5 */
}

static void test_volume_gain(void)
{
    CHECK(pc_volume_gain(0) == 0.0f);
    CHECK_NEAR(pc_volume_gain(100), 1.0, 1e-5);
    CHECK_NEAR(pc_volume_gain(50), 0.031623, 1e-4);
    for (int v = 1; v <= 100; v++) CHECK(pc_volume_gain(v) > pc_volume_gain(v - 1));
}

int main(void)
{
    RUN(test_volume_step);
    RUN(test_volume_step_setting);
    RUN(test_volume_gain);
    return 0;
}
