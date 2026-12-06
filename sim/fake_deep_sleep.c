// SPDX-License-Identifier: LGPL-2.1-or-later
/* Fakes deep_sleep.c: no policy timer; deep_sleep_now only prints what the board would do (console "sleepnow", the sleep test). */
#include <stdio.h>
#include "deep_sleep.h"
void deep_sleep_policy_start(void) {}
void deep_sleep_now(const char *msg) { printf("SIM deep sleep now msg=%s\n", msg ? msg : "-"); }
