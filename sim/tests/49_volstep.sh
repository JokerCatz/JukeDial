# SPDX-License-Identifier: LGPL-2.1-or-later
# --- volstep: the volume change per knob detent is the setting vol_step, 1..5, default 1 (it was a fixed 2). The shared fixture's app.txt pins
# vol_step=2 so the older pieces written for 2 per detent keep their numbers; here the key is removed (unset) to see the default, then 5, then values outside 1..5 (clamped).
vs() { grep '^APP vol out=' <<<"$out" | sed -n "$1p" | sed 's/.* value=\([0-9]*\).*/\1/'; }
# on the now-playing page (mp3 all) the knob is the volume; every `vol` prints one APP vol line ("vol 40" and "vol 58" too)
nowrun volstep_knob "screen on; @0.5; vol 40; mp3 all; @1; unset vol_step; simknob 1; @0.1; vol; seti vol_step 5; simknob 1; @0.1; vol; seti vol_step 3; simknob -1; @0.1; vol; seti vol_step 9; simknob -1; @0.1; vol; seti vol_step 0; simknob -1; @0.1; vol; seti volume_max 60; vol 58; seti vol_step 5; simknob 1; @0.1; vol; vol 40; seti vol_step 3; qs; qs tap vol+; qs tap vol-; qs tap vol-; qs close; vol" && {
    [ "$(vs 2)" = 41 ] || { EVID="default $(vs 2)"; fail volstep_default_one; }
    [ "$(vs 3)" = 46 ] || { EVID="5: $(vs 3)"; fail volstep_five; }
    [ "$(vs 4)" = 43 ] || { EVID="3: $(vs 4)"; fail volstep_three; }
    [ "$(vs 5)" = 38 ] || { EVID="9: $(vs 5)"; fail volstep_clamp_high; }   # 3 -> 9: steps 5 (clamped), not 3 (ignored)
    [ "$(vs 6)" = 37 ] || { EVID="0: $(vs 6)"; fail volstep_clamp_low; }
    [ "$(vs 8)" = 60 ] || { EVID="max: $(vs 8)"; fail volstep_stops_at_max; }
    q() { grep '^APP qs open=' <<<"$out" | sed -n 's/.* vol=\([0-9]*\).*/\1/p' | tr '\n' ' '; }
    [ "$(vs 10)" = 37 ] && [[ "$(q)" == *"43 40 37"* ]] || { EVID="qs $(q) end $(vs 10)"; fail volstep_qs_one_detent; }; }   # quick settings: one press = one detent (3)
