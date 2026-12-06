# SPDX-License-Identifier: LGPL-2.1-or-later
# The USB DAC (小尾巴, app/main/usb_dac.h; the simulator's fake is sim/fake_usb_dac.c): "simusb plug [nodac]" / "simusb unplug" in the player boot,
# the console "usbdac" says what is attached. Task 3: plug / unplug switch the output (app/main/out_pick.c: the last connected of the headset and the DAC wins),
# an unplug pauses, the DAC has its own volume (cfg volume_usb, default 33); the Auracast broadcast is not interrupted (a plug is only recorded).
ud() { grep '^APP usbdac' <<<"$out" | tr '\n' '|'; }
nowrun usbdac_none_at_boot "usbdac" && {
    grep -q '^APP usbdac present=0 rate=0 playing=0 ' <<<"$out" || { EVID="$(ud)"; fail usbdac_none_at_boot_line; }; }
nowrun usbdac_plug "simusb plug; @0.3; usbdac" && {
    grep -q '^APP usbdac present=1 rate=[0-9]* playing=[01] xfers=[0-9]* bad=0 drops=0 hot=0 [0-9a-f]\{4\}:[0-9a-f]\{4\} ' <<<"$out" || { EVID="$(ud)"; fail usbdac_plug_line; }; }
nowrun usbdac_plug_nodac "simusb plug nodac; @0.3; usbdac" && {
    grep -q '^APP usbdac none reason=noaudio$' <<<"$out" || { EVID="$(ud)"; fail usbdac_plug_nodac_line; }; }
nowrun usbdac_unplug "simusb plug; @0.3; usbdac; simusb unplug; @0.3; usbdac" && {
    [ "$(grep -c '^APP usbdac present=1 ' <<<"$out")" = 1 ] && [ "$(grep '^APP usbdac' <<<"$out" | tail -1 | cut -d' ' -f3)" = "present=0" ] || { EVID="$(ud)"; fail usbdac_unplug_line; }; }
# playing with the DAC plugged, the line still answers; the drive mode's own "simusb unplug" is untouched (40_cardsafe)
nowrun usbdac_plug_while_playing "screen on; vol 0; track 3; @2; simusb plug; @0.5; usbdac; simusb unplug; @0.3; usbdac" && {
    { grep -q '^APP usbdac present=1 ' <<<"$out" && grep '^APP usbdac' <<<"$out" | tail -1 | grep -q ' present=0 '; } || { EVID="$(ud)"; fail usbdac_plug_while_playing_line; }; }

# --- Task 3: output switching ("last connected wins")
vs() { grep '^APP vol switch out=' <<<"$out" | sed -E 's/^APP vol switch out=([^ ]+).*/\1/' | tr '\n' ' '; }
uv() { grep '^APP vol out=' <<<"$out" | sed -n "$1p"; }
# plug while playing: the DAC takes the output; unplug: back to the jack and paused
nowrun usbdac_switch_and_pause "screen on; track 1; @2; simusb plug; @0.5; vol; simusb unplug; @0.5; vol; nowmenu -3" && {
    [ "$(vs)" = "usb wired " ] || { EVID="switches: $(vs)"; fail usbdac_switch_usb_then_wired; }
    grep -q '^APP vol out=usb ' <<<"$out" && uv 2 | grep -q '^APP vol out=wired ' || { EVID="$(grep '^APP vol out=' <<<"$out" | tr '\n' '|')"; fail usbdac_switch_current; }
    grep -qx 'APP now paused=1 audio=paused' <<<"$out" || { EVID="$(grep '^APP now paused' <<<"$out")"; fail usbdac_unplug_pauses; }; }
# the DAC plugged, then a headset connects: the headset (last connected); it goes: the DAC again (no pause: the DAC was not pulled)
nowrun usbdac_then_headset "screen on; track 1; @1; simusb plug; @0.3; simbt hp a; @0.3; simbt hp off; @0.3; vol; nowmenu -3" && {
    [ "$(vs)" = "usb bt:020000000001 usb " ] || { EVID="switches: $(vs)"; fail usbdac_headset_wins_then_dac; }
    grep -qx 'APP now paused=0 audio=playing' <<<"$out" || { EVID="$(grep '^APP now paused' <<<"$out")"; fail usbdac_headset_gone_keeps_playing; }; }
# a headset streams, then the DAC is plugged: the DAC (last connected); pulled: back to the headset, paused (every unplug pauses)
nowrun usbdac_headset_then_dac "screen on; track 1; @1; simbt hp a; @0.3; simusb plug; @0.3; simusb unplug; @0.3; vol; nowmenu -3" && {
    [ "$(vs)" = "bt:020000000001 usb bt:020000000001 " ] || { EVID="switches: $(vs)"; fail usbdac_dac_wins_then_headset; }
    grep -qx 'APP now paused=1 audio=paused' <<<"$out" || { EVID="$(grep '^APP now paused' <<<"$out")"; fail usbdac_unplug_to_headset_pauses; }; }
# booted with the DAC already plugged (the attach comes before the player is up): the DAC is the output once the UI runs
SIM_STATE="usb=dac" nowrun usbdac_plugged_at_boot "@0.5; vol; usbdac" && {
    uv 1 | grep -q '^APP vol out=usb value=33 ' || { EVID="$(uv 1) switches: $(vs)"; fail usbdac_boot_plugged_is_output; }
    grep -q '^APP usbdac present=1 ' <<<"$out" || { EVID="$(grep '^APP usbdac' <<<"$out" | tr '\n' '|')"; fail usbdac_boot_plugged_present; }; }
# a device that is not a DAC: no switch
nowrun usbdac_nodac_no_switch "screen on; track 1; @1; simusb plug nodac; @0.5; vol" && {
    ! grep -q '^APP vol switch' <<<"$out" && uv 1 | grep -q '^APP vol out=wired ' || { EVID="switches: $(vs) $(uv 1)"; fail usbdac_nodac_no_switch; }; }
# the DAC's own volume: first plug 33, set 20, unplug -> the jack's own 50, plug again -> 20 (stored as volume_usb, the wired value untouched)
NOWCFG='volume=50' nowrun usbdac_own_volume "screen on; @0.5; simusb plug; @0.3; vol; vol 20; simusb unplug; @0.3; vol; simusb plug; @0.3; vol; cfg volume_usb; cfg volume" && {
    [ "$(uv 1)" = "APP vol out=usb value=33 wired=50" ] || { EVID="$(uv 1)"; fail usbdac_volume_default; }
    [ "$(uv 2)" = "APP vol out=usb value=20 wired=50" ] || { EVID="$(uv 2)"; fail usbdac_volume_set; }          # "vol 20" prints the line too
    [ "$(uv 3)" = "APP vol out=wired value=50 wired=50" ] || { EVID="$(uv 3)"; fail usbdac_volume_jack_own; }
    [ "$(uv 4)" = "APP vol out=usb value=20 wired=50" ] || { EVID="$(uv 4)"; fail usbdac_volume_kept; }
    grep -qx 'APP cfg volume_usb=20' <<<"$out" && grep -qx 'APP cfg volume=50' <<<"$out" || { EVID="$(grep '^APP cfg ' <<<"$out" | tr '\n' '|')"; fail usbdac_volume_stored; }; }
# the Auracast broadcast is not interrupted by a plug (recorded only); when it ends, the DAC takes the output instead of the jack
nowrun usbdac_cast_records "screen on; @0.5; simbt cast 1; @0.1; simusb plug; @0.3; vol; simbt cast 0; @0.3; vol" && {
    uv 1 | grep -q '^APP vol out=cast ' && uv 2 | grep -q '^APP vol out=usb ' || { EVID="$(grep '^APP vol out=' <<<"$out" | tr '\n' '|') switches: $(vs)"; fail usbdac_cast_then_dac; }; }
# ruling 5: a headset already connected whose stream stops and starts again (a suspend, "simbt hp suspend" then "simbt hp a") while the DAC plays
# does not take the output back; only a new connection does. It keeps its place: it goes for real -> the DAC stays; pulled DAC -> the jack
nowrun usbdac_hp_restart_keeps_dac "screen on; track 1; @1; simbt hp a; @0.3; simusb plug; @0.3; simbt hp suspend; @0.3; simbt hp a; @0.3; vol; simbt hp off; @0.3; vol" && {
    [ "$(vs)" = "bt:020000000001 usb usb " ] || { EVID="switches: $(vs)"; fail usbdac_hp_restart_keeps_dac; }
    grep -q '^APP outpick bt=0 now=usb kept=suspend$' <<<"$out" && grep -q '^APP outpick bt=1 now=usb kept=restart$' <<<"$out" || { EVID="$(grep '^APP outpick' <<<"$out" | tr '\n' '|')"; fail usbdac_hp_restart_kept_lines; }
    uv 1 | grep -q '^APP vol out=usb ' && uv 2 | grep -q '^APP vol out=usb ' || { EVID="$(grep '^APP vol out=' <<<"$out" | tr '\n' '|')"; fail usbdac_hp_restart_current; }; }

# --- Task 4: the DAC gets the source's own rate. "simusb plug rate=<hz>" = the CX31993's list (8/16/32/44.1/48/96/192/384k) up to <hz>, 24 bit; plain "simusb plug" = up to 48k.
# The wired ceiling (dac_max_rate, 48k by default) is the I2S DAC's and does not apply. "audio info" prints pipe= (aud_info_t.pipe_rate) and sink=.
ai() { grep '^APP audio info ' <<<"$out" | sed -n "$1p"; }
nowrun usbdac_native_96k "screen on; vol 0; @0.5; simusb plug rate=192000; @0.3; mp3ui; @0.3; simaudiorate 96000 1; mp3 1; @0.5; audio info; usbdac" && {
    ai 1 | grep -q ' src=96000 pipe=96000 .* halvings=0 .* sink=1 ' || { EVID="$(ai 1)"; fail usbdac_native_96k; }
    grep -q '^APP usbdac present=1 .* 8000-192000 24bit$' <<<"$out" || { EVID="$(ud)"; fail usbdac_native_96k_dac_line; }; }
nowrun usbdac_384k_halved "screen on; vol 0; @0.5; simusb plug rate=192000; @0.3; mp3ui; @0.3; simaudiorate 384000 1; mp3 1; @0.5; audio info" && {
    ai 1 | grep -q ' src=384000 pipe=192000 .* why=sink halvings=1 .* sink=1 ' || { EVID="$(ai 1)"; fail usbdac_384k_halved; }; }
# 88.2k is not in the CX31993's list: halved to 44.1k (a rate it takes), never planned at 88.2k
nowrun usbdac_882_to_441 "screen on; vol 0; @0.5; simusb plug rate=384000; @0.3; mp3ui; @0.3; simaudiorate 88200 1; mp3 1; @0.5; audio info" && {
    ai 1 | grep -q ' src=88200 pipe=44100 .* halvings=1 .* sink=1 ' || { EVID="$(ai 1)"; fail usbdac_882_to_441; }; }
# plain plug: 48k as before (96k halved)
nowrun usbdac_plain_48k "screen on; vol 0; @0.5; simusb plug; @0.3; mp3ui; @0.3; simaudiorate 96000 1; mp3 1; @0.5; audio info" && {
    ai 1 | grep -q ' src=96000 pipe=48000 .* why=sink halvings=1 .* sink=1 ' || { EVID="$(ai 1)"; fail usbdac_plain_48k; }; }
# ruling 2: another sink with other rates re-plans what plays. 96k on the DAC, a headset connects (the last connected wins): 48k; it goes: 96k on the DAC again;
# the DAC pulled out (to the headset when it streams, else the jack): the headset's 48k
nowrun usbdac_replan_to_headset "screen on; vol 0; @0.5; simusb plug rate=192000; @0.3; mp3ui; @0.3; simaudiorate 96000 1; mp3 1; @0.5; audio info; simbt hp a; @0.3; audio info; simbt hp off; @0.3; audio info" && {
    { ai 1 | grep -q ' pipe=96000 .* sink=1 ' && ai 2 | grep -q ' pipe=48000 .* why=sink halvings=1 .* sink=1 ' && ai 3 | grep -q ' pipe=96000 .* sink=1 '; } \
      || { EVID="$(grep '^APP audio info ' <<<"$out" | cut -c1-90 | tr '\n' '|')"; fail usbdac_replan_to_headset; }; }
nowrun usbdac_unplug_to_headset_48k "screen on; vol 0; @0.5; simbt hp a; @0.3; simusb plug rate=192000; @0.3; mp3ui; @0.3; simaudiorate 96000 1; mp3 1; @0.5; audio info; simusb unplug; @0.3; audio info" && {
    { ai 1 | grep -q ' pipe=96000 .* sink=1 ' && ai 2 | grep -q ' pipe=48000 .* why=sink halvings=1 .* sink=1 '; } \
      || { EVID="$(grep '^APP audio info ' <<<"$out" | cut -c1-90 | tr '\n' '|')"; fail usbdac_unplug_to_headset_48k; }; }
# a bad rate argument is refused (no plug)
nowrun usbdac_plug_bad_rate "simusb plug rate=1; usbdac" && {
    grep -q '^SIM usb refused plug rate=1$' <<<"$out" && grep -q '^APP usbdac present=0 ' <<<"$out" || { EVID="$(grep '^SIM usb\|^APP usbdac' <<<"$out" | tr '\n' '|')"; fail usbdac_plug_bad_rate; }; }
# board side (no USB in the simulator): the plan takes the sink's rates after the one snapshot (stored before the sink), a 24-bit alt is preferred and written as S24
AS=app/main/audio_svc.c; UD=app/main/usb_dac.c
{ sed -n '/^void audio_svc_set_sink(/,/^}/p' $AS | awk '/__atomic_store_n\(&s_sink_rates/{r=NR} /__ATOMIC_RELEASE/{f=NR} /s_sink = fn;/{if(!s)s=NR} END{exit !(r && f > r && s > f)}' \
  && sed -n '/^static void task(void \*arg)/,/^}/p' $AS | awk '/aud_sink_fn sink = s_sink;/{a=NR} /__atomic_load_n\(&s_sink_rates/{b=NR} END{exit !(a && b > a)}' \
  && grep -q 'if (P.sink != rates || P.sink_gen != gen) { P.sink = rates; P.sink_gen = gen; switch_rate(replan()); info_update(); }' $AS \
  && grep -q 'vol_out_switch(PC_VOUT_USB, NULL, usb_dac_sink, usb_dac_rates());' app/main/out_pick.c \
  && grep -q 'if (a->bits == 24 && (a->subslot == 3 || a->subslot == 4)) return 3;' $UD && grep -q 'if (a->bits == 32 && a->subslot == 4) return 2;' $UD && grep -q 'int16_t h = s32_to_s16((int32_t)v, &rng);' $UD && grep -q 'else if (deep) pc_f32_to_s32(lr + i \* 2, s_ring + j, 2);' $UD; } || fail usbdac_t4_board_order
# fix 1: a hi-res rate the DAC offers but cannot stream (the board: no internal heap for its ISO buffers) lowers the set's ceiling below it and the playing track
# re-plans to the next halving (384k -> 192k), the output stays the DAC (no new switch order, the headset list untouched); a rate at or below 48k, or none plugged: refused
nowrun usbdac_failrate_replans "screen on; vol 0; @0.5; simusb plug rate=384000; @0.3; mp3ui; @0.3; simaudiorate 384000 1; mp3 1; @0.5; audio info; simusb failrate 384000; @0.3; audio info; vol; simusb failrate 48000" && {
    { ai 1 | grep -q ' src=384000 pipe=384000 .* sink=1 ' && ai 2 | grep -q ' src=384000 pipe=192000 .* why=sink halvings=1 .* sink=1 '; } || { EVID="$(grep '^APP audio info ' <<<"$out" | cut -c1-90 | tr '\n' '|')"; fail usbdac_failrate_replans; }
    grep -q '^APP usbdac ceiling=383999 after rate=384000 rc=ESP_ERR_NO_MEM$' <<<"$out" && grep -q '^APP outpick usb rates max=383999 now=usb$' <<<"$out" && grep -q '^APP vol out=usb ' <<<"$out" \
      && grep -q '^SIM usb refused failrate 48000$' <<<"$out" || { EVID="$(grep '^APP usbdac\|^APP outpick\|^SIM usb\|^APP vol out' <<<"$out" | tr '\n' '|')"; fail usbdac_failrate_lines; }; }
grep -q 'if ((e == ESP_ERR_NO_MEM || e == ESP_ERR_NOT_SUPPORTED) && rate > 48000 && rate <= usb_dac_rates()->max) {' app/main/usb_dac.c && grep -q 'build_rates(rate - 1);' app/main/usb_dac.c \
  && grep -q 'if (present && has(PC_EXT_USB)) {' app/main/out_pick.c || fail usbdac_failrate_board

# --- final-review fix wave
# item 5: an idle DAC (the headset is the output) pulled out pauses nothing; the headset keeps playing
nowrun usbdac_idle_unplug_no_pause "screen on; track 1; @1; simusb plug; @0.3; simbt hp a; @0.3; simusb unplug; @0.3; vol; nowmenu -3" && {
    grep -qx 'APP now paused=0 audio=playing' <<<"$out" || { EVID="$(grep '^APP now paused' <<<"$out")"; fail usbdac_idle_unplug_no_pause; }
    uv 1 | grep -q '^APP vol out=bt' || { EVID="$(uv 1) switches: $(vs)"; fail usbdac_idle_unplug_keeps_headset; }; }
# item 8: a suspended headset (kept while the DAC played) is not the output when the DAC goes: the jack stands in until its stream starts again, then the headset
nowrun usbdac_suspended_headset_jack "screen on; track 1; @1; simbt hp a; @0.3; simusb plug; @0.3; simbt hp suspend; @0.3; simusb unplug; @0.3; vol; simbt hp a; @0.3; vol" && {
    [ "$(vs)" = "bt:020000000001 usb wired bt:020000000001 " ] || { EVID="switches: $(vs)"; fail usbdac_suspended_headset_jack; }
    uv 1 | grep -q '^APP vol out=wired ' && uv 2 | grep -q '^APP vol out=bt' || { EVID="$(grep '^APP vol out=' <<<"$out" | tr '\n' '|')"; fail usbdac_suspended_headset_current; }; }
# item 3 (ruling 9): a rate the DAC lacks goes through the LOWRATE stage with the DAC's set as the caps: 44.1k on a 48k-only dongle plays at 48k (no halving);
# 32k on the CX31993 list stays 32k; 352.8k on the 48k-only dongle (beyond the stage's ratio) is refused with the USB DAC's reason, then skipped
nowrun usbdac_441_on_48only "screen on; vol 0; @0.5; simusb plug only=48000; @0.3; mp3ui; @0.3; simaudiorate 44100 1; mp3 1; @0.5; audio info" && {
    ai 1 | grep -q ' src=44100 pipe=48000 .* halvings=0 .* sink=1 ' || { EVID="$(ai 1)"; fail usbdac_441_on_48only; }; }
nowrun usbdac_32k_on_cx "screen on; vol 0; @0.5; simusb plug rate=384000; @0.3; mp3ui; @0.3; simaudiorate 32000 1; mp3 1; @0.5; audio info" && {
    ai 1 | grep -q ' src=32000 pipe=32000 .* halvings=0 .* sink=1 ' || { EVID="$(ai 1)"; fail usbdac_32k_on_cx; }; }
nowrun usbdac_3528_refused "screen on; vol 0; @0.5; simusb plug only=48000; @0.3; mp3ui; @0.3; simaudiorate 352800 1; mp3 1; @1" && {
    grep -q '^APP dac rate: 352800 Hz is not a rate the DAC takes' <<<"$out" && grep -q '^APP skip reason=rate_low rate=352800$' <<<"$out" || { EVID="$(grep '^APP dac rate\|^APP skip' <<<"$out" | tr '\n' '|')"; fail usbdac_3528_refused; }; }
# item 7: a full-speed DAC is not played (no switch)
nowrun usbdac_full_speed "screen on; track 1; @1; simusb plug fs; @0.5; vol; usbdac" && {
    grep -q '^APP usbdac none reason=speed' <<<"$out" && ! grep -q '^APP vol switch' <<<"$out" && uv 1 | grep -q '^APP vol out=wired ' || { EVID="$(ud) switches: $(vs)"; fail usbdac_full_speed; }; }
# board side (no USB, no gain stage in the simulator): item 1, the first block to another sink is silent at the DAC (the FakePod jack's unity gain, a louder
# headset); item 2, every drop path waits the block's length and a refusal leaves the rate out of the set (or, the device stuck, tells out_pick);
# item 3, a read-back that differs is a refusal; item 4, no USB-drive prompt while the DAC is attached; item 6, a timed-out control transfer is leaked
{ grep -q 's_blk_hot = bg.unity || unity_prev || sink != s_blk_sink; s_blk_sink = sink;' $AS \
  && [ "$(grep -c 'drop_wait(frames, rate); return; }' $UD)" = 2 ] \
  && grep -q 'if (now != rate) {' $UD && grep -q 's_excl\[s_nexcl++\] = rate;' $UD && grep -q 'out_pick_usb_refused_post(rate);' $UD \
  && grep -q 'return ESP_ERR_TIMEOUT;' $UD && grep -q '__atomic_load_n(&s_ctl_cur, __ATOMIC_ACQUIRE) == t' $UD \
  && grep -q 'if (usb_dac_present()) pc_plug_hold(&s_plug);' app/main/usb_mode.c \
  && grep -q 'if (P.up && P.sink) return pc_sink_fix(P.sink, raw, p, from);' $AS; } || fail usbdac_fixwave_board
# item 3, a mixer (never halved): colour noise renders at 44.1k; on a 48k-only dongle the firmware's mixer_plan converts it to 48k; unplugged: its own 44.1k again
nowrun usbdac_mixer_converted "screen on; vol 0; @0.5; simusb plug only=48000; @0.3; color 1; @0.5; audio info; simusb unplug; @0.3; audio info" && {
    ai 1 | grep -q ' src=44100 pipe=48000 ' && ai 2 | grep -q ' src=44100 pipe=44100 ' || { EVID="$(grep '^APP audio info ' <<<"$out" | cut -c1-90 | tr '\n' '|')"; fail usbdac_mixer_converted; }; }
