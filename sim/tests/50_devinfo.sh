# SPDX-License-Identifier: LGPL-2.1-or-later
# --- 裝置資訊頁 / device info (plan 2026-12-06-device-info, app/main/ui/scr_devinfo.c): the read-only page of the hardware's raw values, opened from 設定 > 系統 (its first row)
# and from the playing details page (scr_meta). The round part runs in make sim-test; the FakePod part only from sim/test_fp.sh (DEVINFO_FP=1, $SIM is the square simulator
# there): its headphone group (the sim's HPLOAD answers 17 ohm on both channels), the IMU row (simimu 0 0 makes the fake IMU present), no haptic / microphone rows.
# DEVINFO_SHOTS=<dir>: the screenshots are copied there for a look (otherwise they live and die in $T).
dpl() { grep '^APP devinfo page ' <<<"$out" | sed 's/^APP devinfo page //'; }   # the page's shown texts (every "devinfo page" of the run, in order)
dshot() { [ -n "$DEVINFO_SHOTS" ] && mkdir -p "$DEVINFO_SHOTS" && cp "$T/$1.png" "$DEVINFO_SHOTS/" 2>/dev/null; true; }

if [ -z "$DEVINFO_FP" ]; then
# the round board: 系統's first row opens it; each group that the board has, no headphone group, no power chip / battery / IMU rows; the card row opens Card diagnostics
nowrun devinfo_round_page "screen on; @0.5; setui; @0.3; settings group system; settings rows; back; settings key devinfo; @0.5; uitop; devinfo page; shot $T/di_round.png; knob 30; @0.3; shot $T/di_round_end.png; devinfo tap card; @0.3; uitop; back; @0.3; uitop" && {
    first=$(grep '^APP settings row=' <<<"$out" | head -1)
    [[ $first == *"Device info"* || $first == *"裝置資訊"* ]] || { EVID="$first"; fail devinfo_settings_first_row; }
    [ "$(grep '^APP uitop' <<<"$out" | tr '\n' '|')" = "APP uitop devinfo|APP uitop cardtest|APP uitop devinfo|" ] || { EVID="$(grep '^APP uitop' <<<"$out" | tr '\n' '|')"; fail devinfo_round_open_card_back; }
    p=$(dpl)
    grep -qx 'Board: jc3636f118\|型號：jc3636f118' <<<"$p" || { EVID="$(head -3 <<<"$p" | tr '\n' '|')"; fail devinfo_round_board; }
    grep -qx 'DAC chip: PCM5102A\|DAC 晶片：PCM5102A' <<<"$p" || fail devinfo_round_dac;
    grep -qx 'Capacity: 31.9 GB\|容量：31.9 GB' <<<"$p" || { EVID="$(grep -i 'capa\|容量' <<<"$p" | tr '\n' '|')"; fail devinfo_round_card_si; }
    ! grep -qiE '^(Headphones|耳機|Measure headphone|量測耳機|Power chip|電源晶片|Battery:|電量|Motion sensor|動作感測器|Clock chip|時鐘晶片)' <<<"$p" || { EVID="$(grep -iE 'Headphones|耳機|Power chip|電源晶片|Battery:|電量|Motion|動作|Clock chip|時鐘' <<<"$p" | tr '\n' '|')"; fail devinfo_round_only_its_parts; }
    ! grep -qiE 'SSID|MAC' <<<"$p" || fail devinfo_round_no_ssid_mac
    for f in di_round di_round_end; do grep -qx "SIM shot $T/$f.png 360x360" <<<"$out" || fail "devinfo_round_shot_$f"; dshot $f; done; }
# the playing details page: its 裝置資訊 row opens the page
nowrun devinfo_from_meta "screen on; vol 0; @0.5; mp3 all; @1; uipush meta; @0.3; devinfo tap meta; @0.3; uitop" && {
    [ "$(grep '^APP uitop' <<<"$out" | tail -1)" = "APP uitop devinfo" ] || { EVID="$(grep '^APP uitop\|no meta' <<<"$out" | tr '\n' '|')"; fail devinfo_meta_row_opens; }; }
# Bluetooth headphones carry the sound: 目前輸出 says so, the sound-output group has no 播放 line (the Bluetooth group shows the live link line)
nowrun devinfo_bt_headphones "screen on; vol 0; @0.5; simbt mode 2; simbt hp a; @0.3; mp3 1; @0.6; setui; @0.3; settings key devinfo; @0.5; devinfo page" && {
    p=$(dpl)
    grep -qx 'Output: Bluetooth headphones' <<<"$p" && ! grep -q '^Playing:' <<<"$p" && grep -q '^Streaming: ' <<<"$p" || { EVID="$(grep '^Output\|^Playing\|^Streaming' <<<"$p" | tr '\n' '|')"; fail devinfo_bt_no_play_line; }; }
# headphones mode, a headset connected AND the USB DAC plugged: the USB DAC carries the sound. out_status_get reports it as with the USB DAC alone (not the Bluetooth link):
# the details block says no Bluetooth output, the page has 目前輸出 USB DAC and no 播放 line; the headset's own link lines (outstat bt=) still say it is connected
nowrun devinfo_usb_with_headset "screen on; vol 0; @0.5; simbt mode 2; simbt hp a; @0.3; mp3 1; @0.3; simusb plug; @0.6; outstat en; setui; @0.3; settings key devinfo; @0.5; devinfo page" && {
    p=$(dpl)
    grep -qx 'Output: USB DAC' <<<"$p" && ! grep -q '^Playing:' <<<"$p" || { EVID="$(grep '^Output\|^Playing' <<<"$p" | tr '\n' '|')"; fail devinfo_usb_headset_page; }
    ! grep -q '^APP outstat block Output: Bluetooth' <<<"$out" && grep -q '^APP outstat kind=1 ' <<<"$out" || { EVID="$(grep '^APP outstat kind\|^APP outstat block Output' <<<"$out" | tr '\n' '|')"; fail devinfo_usb_headset_outstat_not_bt; }
    grep -q '^APP outstat bt=Streaming: ' <<<"$out" || { EVID="$(grep '^APP outstat bt=' <<<"$out")"; fail devinfo_usb_headset_link_still_up; }; }
# the USB dongle line: nothing -> not detected; a DAC plugged -> its name, bit depth and rates; the row below re-reads (the console tap = a click on it)
nowrun devinfo_usb_line "screen on; vol 0; @0.5; setui; @0.3; settings key devinfo; @0.5; devinfo page; simusb plug; @2.5; devinfo page; devinfo tap usb; @0.3; devinfo page" && {
    p=$(dpl)
    grep -qx 'USB dongle: not detected\|USB 小尾巴：沒偵測到' <<<"$p" || { EVID="$(grep -i 'USB' <<<"$p" | head -3 | tr '\n' '|')"; fail devinfo_usb_none; }
    grep -qE '^(USB dongle|USB 小尾巴)[:：] ?hifi audio · 16 bit · 8–48 kHz$' <<<"$p" || { EVID="$(grep -i 'USB' <<<"$p" | tr '\n' '|')"; fail devinfo_usb_dac; }
    grep -qx 'Detect the USB dongle again\|重新偵測 USB 小尾巴' <<<"$p" || fail devinfo_usb_row
    grep -q '^APP usbdac rescan devices=1$' <<<"$out" || { EVID="$(grep '^APP usbdac' <<<"$out" | tr '\n' '|')"; fail devinfo_usb_rescan_called; }; }
fi

if [ -n "$DEVINFO_FP" ]; then
dfp() {   # <check> <commands>: a fresh fixture with the repo fonts, the square simulator; sets out; a sanitizer line or an "APP ui leak" fails the check
    [ -n "$CASE" ] && ! [[ $1 =~ $CASE ]] && return 1
    rm -rf "$T/di"; cp -r sim/fixture "$T/di"; mkdir -p "$T/di/_player"; [ -d fonts ] && ln -s "$PWD/fonts" "$T/di/_player/fonts"
    out=$(SIM_FP=1 $SIM --headless --root "$T/di" --cmd "screen on; vol 0; @0.5; $2" 2>&1); local rc=$?
    if [ $rc != 0 ] || grep -q 'Sanitizer\|runtime error\|^APP ui leak' <<<"$out"; then
        EVID="rc=$rc $(grep -m3 'ERROR: AddressSanitizer\|^SUMMARY\|runtime error\|^APP ui leak' <<<"$out" | tr '\n' ' ')"; fail "$1"; return 1
    fi
}
# 繁中: the page while playing, the two taps (the first only arms the row), the 17 ohm pair; playback paused for it and played on
dfp devinfo_fp_measure "simimu 0 0; mp3 all; @1; setui; @0.3; settings key devinfo; @0.5; nowmenu -3; devinfo page; knob 11; @0.3; shot $T/di_fp.png; devinfo tap meas; @0.2; shot $T/di_fp_arm.png; devinfo page; devinfo tap meas; @0.5; shot $T/di_fp_17.png; devinfo page; nowmenu -3" && {
    p1=$(awk '/^APP devinfo page end/{exit} /^APP devinfo page /{sub(/^APP devinfo page /,""); print}' <<<"$out")
    p3=$(grep '^APP devinfo page ' <<<"$out" | sed 's/^APP devinfo page //' | awk '/^end$/{n++; next} n==2')
    grep -qx '型號：fakepod' <<<"$p1" || { EVID="$(head -3 <<<"$p1" | tr '\n' '|')"; fail devinfo_fp_board; }
    grep -qx '電源晶片：AXP2101' <<<"$p1" && grep -qx '動作感測器：有回應' <<<"$p1" && grep -qx '耳機' <<<"$p1" || { EVID="$(grep '晶片\|感測\|耳機' <<<"$p1" | tr '\n' '|')"; fail devinfo_fp_parts; }
    ! grep -qE '^(震動馬達|麥克風)' <<<"$p1" || fail devinfo_fp_no_round_parts
    grep -qx '還沒量' <<<"$p1" || fail devinfo_fp_not_measured_yet
    grep -q '^會暫停播放約 2 秒，建議先拿下耳機|再點一次開始$' <<<"$(grep '^APP devinfo page ' <<<"$out" | sed 's/^APP devinfo page //' | awk '/^end$/{n++; next} n==1')" || fail devinfo_fp_first_tap_arms
    grep -qx '左：17 Ω|右：17 Ω' <<<"$p3" || { EVID="$(grep '左\|量' <<<"$p3" | tr '\n' '|')"; fail devinfo_fp_17_ohm; }
    grep -q '^APP hpload L=17 Ω R=17 Ω inv=0 paused=1 err=ESP_OK' <<<"$out" || { EVID="$(grep '^APP hpload' <<<"$out")"; fail devinfo_fp_paused_for_it; }
    # Review Focus 1: playing before, the source paused while the shim measured (the fake audio service logs its state at that moment), playing again after
    [ "$(grep '^APP now paused=\|^SIM hpload audio=' <<<"$out" | tr '\n' '|')" = "APP now paused=0 audio=playing|SIM hpload audio=paused|APP now paused=0 audio=playing|" ] || { EVID="$(grep '^APP now paused=\|^SIM hpload' <<<"$out" | tr '\n' '|')"; fail devinfo_fp_resumes_after; }
    for f in di_fp di_fp_arm di_fp_17; do grep -qx "SIM shot $T/$f.png 460x460" <<<"$out" || fail "devinfo_fp_shot_$f"; dshot $f; done; }
# English: the same page and result in the other language; a Bluetooth / USB sink is the output: nothing measured, the page says to switch
dfp devinfo_fp_en "lang en; simimu 0 0; setui; @0.3; settings key devinfo; @0.5; knob 11; @0.3; devinfo tap meas; devinfo tap meas; @0.5; shot $T/di_fp_en.png; devinfo page; back; @0.3; vol 0; mp3 all; @1; simsink 1; @0.3; setui; @0.3; settings key devinfo; @0.5; devinfo tap meas; devinfo tap meas; @0.5; devinfo page" && {
    p=$(dpl)
    grep -qx 'Left: 17 Ω|Right: 17 Ω' <<<"$p" || { EVID="$(grep 'Left\|easur' <<<"$p" | tr '\n' '|')"; fail devinfo_fp_en_17_ohm; }
    grep -qx 'Switch to the wired output to measure' <<<"$p" || { EVID="$(grep '^APP hpload' <<<"$out" | tr '\n' '|')"; fail devinfo_fp_sink_says_switch; }
    grep -qx "SIM shot $T/di_fp_en.png 460x460" <<<"$out" || fail devinfo_fp_en_shot; dshot di_fp_en; }
fi
