// SPDX-License-Identifier: LGPL-2.1-or-later
#include "pc/pc_outpick.h"
#include "pc_test.h"

static void test_last_wins(void)
{
    pc_outpick_t s = { 0 };
    CHECK_EQ_INT(pc_outpick_now(&s), PC_EXT_NONE);
    CHECK_EQ_INT(pc_outpick_event(&s, PC_EXT_USB, true), PC_EXT_USB);
    CHECK_EQ_INT(pc_outpick_event(&s, PC_EXT_BT, true), PC_EXT_BT);      /* the last one connected wins */
    CHECK_EQ_INT(pc_outpick_event(&s, PC_EXT_BT, false), PC_EXT_USB);    /* it goes: the one still there */
    CHECK_EQ_INT(pc_outpick_now(&s), PC_EXT_USB);

    pc_outpick_t t = { 0 };
    pc_outpick_event(&t, PC_EXT_BT, true);
    CHECK_EQ_INT(pc_outpick_event(&t, PC_EXT_USB, true), PC_EXT_USB);
    CHECK_EQ_INT(pc_outpick_event(&t, PC_EXT_USB, false), PC_EXT_BT);

    pc_outpick_t u = { 0 };
    pc_outpick_event(&u, PC_EXT_USB, true);
    CHECK_EQ_INT(pc_outpick_event(&u, PC_EXT_USB, false), PC_EXT_NONE);  /* nothing left: the device's own output */
    CHECK_EQ_INT(u.n, 0);
}

static void test_repeats(void)
{
    pc_outpick_t s = { 0 };
    pc_outpick_event(&s, PC_EXT_USB, true);
    CHECK_EQ_INT(pc_outpick_event(&s, PC_EXT_USB, true), PC_EXT_USB);    /* a repeated arrival is not added twice */
    CHECK_EQ_INT(s.n, 1);
    CHECK_EQ_INT(pc_outpick_event(&s, PC_EXT_BT, false), PC_EXT_USB);    /* a leave of one not in the list: no change */
    CHECK_EQ_INT(s.n, 1);
    CHECK_EQ_INT(pc_outpick_event(&s, PC_EXT_NONE, true), PC_EXT_USB);   /* NONE is never in the list */
    CHECK_EQ_INT(s.n, 1);
    pc_outpick_event(&s, PC_EXT_BT, true);
    CHECK_EQ_INT(pc_outpick_event(&s, PC_EXT_USB, true), PC_EXT_USB);    /* a repeated arrival moves it to the end */
    CHECK_EQ_INT(s.n, 2);
}

static void test_pause(void)
{
    CHECK(pc_outpick_pause(PC_EXT_USB, false, true));                    /* the USB DAC pulled out while it was the output: pause */
    CHECK(!pc_outpick_pause(PC_EXT_USB, false, false));                  /* fix wave: an idle DAC pulled out (the headset plays): no pause */
    CHECK(!pc_outpick_pause(PC_EXT_BT, false, true));
    CHECK(!pc_outpick_pause(PC_EXT_USB, true, true));
}

int main(void)
{
    RUN(test_last_wins);
    RUN(test_repeats);
    RUN(test_pause);
    return 0;
}
