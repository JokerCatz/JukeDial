# SPDX-License-Identifier: LGPL-2.1-or-later
# The round board's deep sleep (app/main/deep_sleep.c; the simulator fakes the sleep itself, sim/fake_deep_sleep.c): the console "sleepnow" switches the screen off and goes to sleep;
# the setting row (cfg "autooff", the FakePod's auto power-off setting) is there on the round board and reads Auto sleep. The real sleep, the knob wake and the timer are board tests.
nowrun deepsleep_sleepnow "screen on; @0.5; sleepnow; @0.3" && {
    grep -qx 'SIM deep sleep now msg=-' <<<"$out" || { EVID="$(grep -i 'sleep' <<<"$out" | head -3 | tr '\n' '|')"; fail deepsleep_sleepnow; }; }
nowrun deepsleep_row "$ALLROWS" && {
    grep -qx 'APP settings row=Auto sleep: 30 min' <<<"$out" || { EVID="$(grep '^APP settings row' <<<"$out" | grep -i 'sleep\|off' | tr '\n' '|')"; fail deepsleep_row; }; }
