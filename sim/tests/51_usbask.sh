# SPDX-License-Identifier: LGPL-2.1-or-later
# The ask of the normal mode when a computer is plugged in on the drive side (app/main/ui/scr_usbask.c; "uipush usbask"): a ring of three cells, 進入 USB 模式 /
# 說明 / 關閉. The first tap on Enter shows what the function mix (SIM_STATE extusb=<0..2>) can do in the centre, the second restarts into the mode (the simulator
# prints "APP usb_mode request"); Help opens HELP_USBMODE (it names the mix); Close leaves. Round board (the cells: Enter at 60,290, Help at 40,180, Close at 180,330, the bottom cell).
ask_hint() { grep '^APP ring ' <<<"$out" | sed -n "$1p" | sed 's/.*center=//; s/ n=3$//'; }
for e in 0 1 2; do
    case $e in 0) want="Drive, sound card, keys/Reboots, music stops";; 1) want="Drive, keys/Reboots, music stops";; 2) want="Sound card, keys/Reboots, music stops";; esac
    SIM_STATE=extusb=$e nowrun usbask_hint_$e "screen on; @0.5; uipush usbask; @0.5; ring; simtap 60 290; @0.4; ring" && {
        [ "$(ask_hint 2)" = "$want" ] || { EVID="$(grep '^APP ring ' <<<"$out" | tr '\n' '|')"; fail usbask_hint_$e; }; }
done
nowrun usbask_cells "screen on; @0.5; uipush usbask; @0.5; ring" && {
    grep -q '^APP ring page=0/1 sel=-1 center=Plugged in on the drive side/(settings: turn the plug over) n=3$' <<<"$out" || { EVID="$(grep '^APP ring ' <<<"$out")"; fail usbask_three_cells; }; }
nowrun usbask_second_tap_requests "screen on; @0.5; uipush usbask; @0.5; simtap 60 290; @0.4; simtap 60 290; @0.4" && {
    grep -q '^APP usb_mode request$' <<<"$out" || fail usbask_enter_requests; }
nowrun usbask_help "screen on; @0.5; uipush usbask; @0.5; simtap 40 180; @0.4; simtap 40 180; @0.6; uitop; help show" && {
    grep -q '^APP uitop explain$' <<<"$out" && grep -q '^APP explain id=usbmode ' <<<"$out" || { EVID="$(grep '^APP uitop\|^APP explain' <<<"$out" | tr '\n' '|')"; fail usbask_help_opens; }; }
nowrun usbask_close "screen on; @0.5; uipush usbask; @0.5; simtap 180 330; @0.4; simtap 180 330; @0.5; uitop" && {
    ! grep -q '^APP uitop usb_ask$' <<<"$out" || fail usbask_close_leaves; }
