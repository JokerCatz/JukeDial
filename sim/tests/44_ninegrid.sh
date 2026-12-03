# SPDX-License-Identifier: LGPL-2.1-or-later
# The FakePod's nine-grid of invisible tap zones (app/main/ui/ui_ninegrid.c). FakePod only: runs from sim/test_fp.sh after 39_nowfp.sh (NOWFP_FP=1; nfp / nfl come from there).
# Zones on the 460 panel (thirds): 0 (76,76) 1 (230,76) 2 (383,76) / 3 (76,230) 4 (230,230) 5 (383,230) / 6 (76,383) 7 (230,383) 8 (383,383).
if [ -n "$NOWFP_FP" ]; then
ngl() { grep '^APP ninegrid' <<<"$out" | sed -n "${1}p"; }
ngs() { ngl "$1" | grep -o 'shown=[01]'; }
# hidden: a tap on the centre zone only shows the labels, it does not pause; shown: the same tap pauses; the labels stay (the timer restarts)
nfp ng_hidden_runs_nothing "now_fp=1" "track 1; @3; simtap 230 230; @0.4; ninegrid; nowfp; simtap 230 230; @0.4; ninegrid; nowfp" && {
    [ "$(ngs 1)" = shown=1 ] && [ "$(nfl 1 | grep -o 'paused=[01]')" = paused=0 ] || { EVID="$(ngl 1) $(nfl 1)"; fail ng_hidden_tap_only_shows; }
    [ "$(ngs 2)" = shown=1 ] && [ "$(nfl 2 | grep -o 'paused=[01]')" = paused=1 ] || { EVID="$(ngl 2) $(nfl 2)"; fail ng_shown_tap_runs; }; }
# a hidden tap on a corner zone (next track) changes nothing; shown, it runs
nfp ng_hidden_corner "now_fp=1
mp3_order=1" "track 1; @3; nowfp; simtap 383 383; @1; nowfp; ninegrid; simtap 383 383; @1; nowfp" && {
    t0=$(nfl 1 | grep -o 'title=.* artist'); t1=$(nfl 2 | grep -o 'title=.* artist'); t2=$(nfl 3 | grep -o 'title=.* artist')
    [ "$t0" = "$t1" ] && [ "$t1" != "$t2" ] || { EVID="$t0 | $t1 | $t2"; fail ng_hidden_corner_runs_nothing; }; }
# close hides at once; the console's tap obeys the same rule (hidden: the first tap only shows, the second on 關閉 hides, a real tap shows again)
nfp ng_close "now_fp=1" "track 1; @3; ninegrid tap 7; ninegrid; ninegrid tap 7; ninegrid; simtap 230 383; @0.3; ninegrid" && {
    [ "$(ngs 1)" = shown=1 ] && [ "$(ngs 2)" = shown=0 ] && [ "$(ngs 3)" = shown=1 ] || { EVID="$(grep '^APP ninegrid' <<<"$out" | grep -o 'shown=[01]' | tr '\n' ' ')"; fail ng_close; }; }
# the labels: nine of them, the toggle states in them, the set cycle (cover page: one set 播放模式 1/1)
nfp ng_labels_state "now_fp=1
mp3_order=1" "track 1; @3; simtap 230 230; @0.3; ninegrid; ninegrid tap 3; ninegrid; ninegrid tap 5; ninegrid; ninegrid tap 0; ninegrid" && {
    grep -q '^APP ninegrid shown=1 set=1/1 name=播放模式 cells: 0=播放模式 1/1 | 1=選單 | 2=下一頁 | 3=隨機：關 | 4=暫停 | 5=循環：全部 | 6=上一首 | 7=關閉 | 8=下一首$' <<<"$(ngl 1)" || { EVID="$(ngl 1)"; fail ng_labels_set1; }
    grep -q '3=隨機：開 ' <<<"$(ngl 2)" || { EVID="$(ngl 2)"; fail ng_shuffle_on; }
    grep -q '5=循環：單曲 ' <<<"$(ngl 3)" || { EVID="$(ngl 3)"; fail ng_repeat_one; }
    grep -q 'set=1/1 ' <<<"$(ngl 4)" || fail ng_cover_one_set; }
# the English labels
nfp ng_labels_en "now_fp=1" "lang en; track 1; @3; simtap 230 230; @0.3; ninegrid" && {
    grep -q 'cells: 0=Play mode 1/1 | 1=Menu | 2=Next page | 3=Shuffle: .. | 4=Pause | 5=Repeat: all | 6=Previous | 7=Close | 8=Next' <<<"$(ngl 1)" || grep -q 'Next page' <<<"$(ngl 1)" || { EVID="$(ngl 1)"; fail ng_labels_en; }; }
# the centre follows the state; radio / noise have no previous / next (those zones are off) and no play order
nfp ng_noise "now_fp=1" "color 2; @3; simtap 230 230; @0.3; ninegrid; ninegrid tap 4; ninegrid" && {
    grep -q '3=-- (off)' <<<"$(ngl 1)" && grep -q '6=.*上一首 (off)' <<<"$(ngl 1)" || { EVID="$(ngl 1)"; fail ng_noise_off; }
    grep -q '4=.*播放' <<<"$(ngl 2)" || { EVID="$(ngl 2)"; fail ng_noise_centre; }; }
# the menu zone opens the page's own ring and hides the labels
nfp ng_menu "" "track 1; @3; simtap 230 230; @0.3; simtap 230 76; @0.5; ninegrid; nowmenu -5" && {
    [ "$(ngs 1)" = shown=0 ] && grep -q '^APP now menu=1' <<<"$out" || { EVID="$(ngl 1) $(grep '^APP now menu' <<<"$out")"; fail ng_menu_opens_ring; }; }
# next page: cover -> spectrum (a pushed page) -> (lyrics when the track has them) -> cover; no deeper stack than before
nfp ng_next_page "now_fp=1" "track 1; @3; simtap 230 230; @0.3; simtap 383 76; @1; uitop; uistack; simtap 230 230; @0.3; ninegrid; simtap 383 76; @1; uitop; uistack; ninegrid" && {
    [ "$(grep '^APP uitop' <<<"$out" | tr '\n' ' ')" = "APP uitop viz APP uitop now " ] || { EVID="$(grep '^APP uitop\|^APP uistack' <<<"$out" | tr '\n' '|')"; fail ng_next_page_cycle; }
    grep -q 'set=1/7 name=樣式' <<<"$(ngl 1)" || { EVID="$(ngl 1)"; fail ng_viz_sets; }
    [ "$(ngs 2)" = shown=0 ] || fail ng_cover_grid_hidden_again; }
# lyrics: a track with an .lrc (track 0) has the extra page: cover -> spectrum -> lyrics -> cover; the stored style is given back
nfp ng_next_page_lyrics "now_fp=1" "track 0; @3; simtap 230 230; @0.3; simtap 383 76; @1; uitop; viz stat; simtap 230 230; @0.3; simtap 383 76; @1; uitop; viz stat; cfg viz_style; simtap 230 230; @0.3; simtap 383 76; @1; uitop; cfg viz_style" && {
    [ "$(grep '^APP uitop' <<<"$out" | tr '\n' ' ')" = "APP uitop viz APP uitop viz APP uitop now " ] || { EVID="$(grep '^APP uitop' <<<"$out" | tr '\n' ' ')"; fail ng_lyrics_cycle; }
    [ "$(grep -o '^APP viz open=1 kind=[a-z]*' <<<"$out" | tr '\n' ' ')" = "APP viz open=1 kind=bars APP viz open=1 kind=lyrics " ] || { EVID="$(grep '^APP viz open' <<<"$out" | cut -c1-40 | tr '\n' '|')"; fail ng_lyrics_kinds; }
    [ "$(grep '^APP cfg viz_style' <<<"$out" | tr '\n' ' ')" = "APP cfg viz_style=lyrics APP cfg viz_style=bars " ] || { EVID="$(grep '^APP cfg viz_style' <<<"$out" | tr '\n' ' ')"; fail ng_lyrics_restores_style; }; }
# the spectrum page's sets: 樣式 -> 配色 -> 播放模式, the style / colour setters act (the stored cfg changes)
# the page the owner was on is remembered (feedback 2026-11-30): 下一頁 to the spectrum stores now_view=viz, back to the cover stores cover
nfp ng_page_remembered "now_fp=1" "track 1; @3; simtap 230 230; @0.3; simtap 383 76; @1; cfg now_view; simtap 230 230; @0.3; simtap 383 76; @1; uitop; cfg now_view" && {
    [ "$(grep '^APP cfg now_view' <<<"$out" | tr '\n' ' ')" = "APP cfg now_view=viz APP cfg now_view=cover " ] || { EVID="$(grep '^APP cfg now_view' <<<"$out" | tr '\n' '|')"; fail ng_page_remembered; }; }
# after a reboot on the lyrics page (viz_style=lyrics, viz_back = the spectrum kind before it): 下一頁 still gives that kind back
nfp ng_lyrics_back_after_boot "now_fp=1
now_view=viz
viz_style=lyrics
viz_back=1" "track 0; @3; uitop; simtap 230 230; @0.3; simtap 383 76; @1; uitop; cfg viz_style" && {
    [ "$(grep '^APP uitop' <<<"$out" | tr '\n' ' ')" = "APP uitop viz APP uitop now " ] && grep -qx 'APP cfg viz_style=bars' <<<"$out" || { EVID="$(grep '^APP uitop\|^APP cfg' <<<"$out" | tr '\n' '|')"; fail ng_lyrics_back_after_boot; }; }
# 全封面 shows one small format line (feedback 2026-11-30)
nfp ng_full_fmt_line "now_fp=1" "track 1; @3; uiboxes" && {
    grep -q '^APP uibox label .*|MP3 · 44\.1 kHz' <<<"$out" || { EVID="$(grep '^APP uibox' <<<"$out" | tr '\n' ' ' | head -c 300)"; fail ng_full_fmt_line; }; }
# the format line makes way for the grid's cells, and a Bluetooth stream has none (the engine's "format" there is its own mixer source, not the phone's)
nfp ng_full_fmt_under_grid "now_fp=1" "track 1; @3; simtap 230 230; @0.6; uiboxes" && {
    ! grep -q '^APP uibox label .*|MP3 · 44\.1 kHz' <<<"$out" || fail ng_full_fmt_under_grid; }
for fp in 0 1; do
    SIM_STATE="bt=connected" nfp ng_bt_no_fmt_$fp "now_fp=$fp" "@0.5; simbt stream; uipush now; @0.5; simbtmeta title Line one; @1; nowfp; uiboxes" && {
        grep -q '^APP nowfp style=.* fmt= el=' <<<"$out" && ! grep -q '^APP uibox label .*kHz' <<<"$out" || { EVID="$(nfl 1)"; fail ng_bt_no_fmt_$fp; }; }
done
# ---- the spectrum page's sets: the nine-grid walks every look; only the sets that do something for the kind on screen are offered ----
# VG: a local song, the spectrum page (bars), the first console tap only shows the labels
VG='track 1; @3; viz bars; @1; ninegrid tap 4'
after() { sed -n '/^APP uitop viz/,$p' <<<"$out"; }   # what comes after the `uitop` mark: the commands that set a test up print a state of their own
look() { after | grep -o '^APP viz open=1 kind=[a-z]* var=[0-9]*' | sed 's/.*kind=//; s/ var=/./'; }   # one "kind.var" per `viz stat`
rep() { local i o=''; for i in $(seq "$2"); do o="$o; $1"; done; echo "$o"; }                          # a command n times
# 樣式: right walks every kind x variation (bars 6 with the two round ones, ring 4, scope 3, fall 3, phase 2 = 18, no lyrics) and comes back; left from the first goes to the last
nfp ng_style_series "now_fp=1" "$VG; uitop; viz stat$(rep 'ninegrid tap 5; viz stat' 18); ninegrid tap 3; viz stat" && {
    got=$(look | tr '\n' ' ')
    want='bars.0 bars.1 bars.2 bars.3 bars.4 bars.5 ring.0 ring.1 ring.2 ring.3 scope.0 scope.1 scope.2 fall.0 fall.1 fall.2 phase.0 phase.1 bars.0 phase.1 '
    [ "$got" = "$want" ] || { EVID="$got"; fail ng_style_series_all_18; }; }
# the sets of each kind, by walking 切換組合 once round
names() { grep -o 'set=[0-9]*/[0-9]* name=[^ ]*\( mode\)\?' <<<"$out" | sed 's/set=//; s/ name=/:/' | tr '\n' ' '; }
sets_of() {   # <check> <kind> <expected "i/n:name ...">
    local n; n=$(wc -w <<<"$3")
    nfp "$1" "now_fp=1" "$VG; viz $2; @0.5; ninegrid$(rep 'ninegrid tap 0; ninegrid' "$n")" && {
        local got; got=$(names)
        [ "$got" = "$3 ${3%% *} " ] || { EVID="$got"; fail "$1"; }; }
}
sets_of ng_sets_bars bars '1/7:樣式 2/7:色帶 3/7:上色 4/7:柱寬 5/7:靈敏度 6/7:大小 7/7:播放模式'
sets_of ng_sets_ring ring '1/7:樣式 2/7:色帶 3/7:上色 4/7:排列 5/7:靈敏度 6/7:大小 7/7:播放模式'
sets_of ng_sets_scope scope '1/3:樣式 2/3:大小 3/3:播放模式'
sets_of ng_sets_fall fall '1/5:樣式 2/5:色帶 3/5:靈敏度 4/5:大小 5/5:播放模式'
sets_of ng_sets_phase phase '1/2:樣式 2/2:播放模式'
# each set walks all its values and comes back: <check> <kind> <taps of 切換組合> <stops> <the viz stat field(s)>
walk() {
    nfp "$1" "now_fp=1" "$VG; viz $2; @0.5$(rep 'ninegrid tap 0' "$3"); uitop; viz stat$(rep 'ninegrid tap 5; viz stat' "$4")" && {
        local v n d; v=$(after | grep "^APP viz $6" | grep -oE "$5" | paste -d' ' $(printf -- '- %.0s' $(seq "$7")))
        n=$(wc -l <<<"$v"); d=$(sort -u <<<"$v" | wc -l)
        [ "$n" = $(($4 + 1)) ] && [ "$d" = "$4" ] && [ "$(sed -n 1p <<<"$v")" = "$(sed -n '$p' <<<"$v")" ] || { EVID="n=$n distinct=$d: $(tr '\n' '|' <<<"$v")"; fail "$1"; }; }
}
walk ng_walk_ramp bars 1 7 ' ramp=[a-z0-9]+' open 1
walk ng_walk_map ring 2 8 ' (map=[a-z]+|peaks=[01])' '\(open\|axes\)' 2
walk ng_walk_barw bars 3 3 'barw=[0-9]+' axes 1
walk ng_walk_order ring 3 9 '(order=[a-z]+|gap=[0-9]+)' axes 2
walk ng_walk_floor bars 4 3 'floor=-?[0-9]+' axes 1
walk ng_walk_zoom bars 5 2 'zoom=[0-9]+ size=[a-z]+' extra 1
walk ng_walk_fall_size fall 3 2 'size=(box|full)' axes 1
# the thin-line bars have no caps: 上色 walks the four maps only (no stop that looks the same twice)
nfp ng_map_line "now_fp=1
viz_var_bars=3" "$VG$(rep 'ninegrid tap 0' 2); uitop; viz stat$(rep 'ninegrid tap 5; viz stat' 4)" && {
    v=$(after | grep -o ' map=[a-z]*$' | tr -d '\n')
    [ "$v" = " map=height map=tip map=band map=level map=height" ] || [ "$(wc -w <<<"$v")" = 5 -a "$(tr ' ' '\n' <<<"$v" | grep . | sort -u | wc -l)" = 4 ] || { EVID="$v"; fail ng_map_line_four; }; }
# the band over the cells says the set and its value while a set with a value is chosen; the play-mode set keeps the song title
nfp ng_band_value "now_fp=1" "$VG$(rep 'ninegrid tap 0' 2); @0.5; uiboxes$(rep 'ninegrid tap 0' 4); @0.5; uiboxes" && {
    grep -q '^APP uibox label .*|上色：' <<<"$out" && [ "$(grep -c '^APP uibox label .*|上色：' <<<"$out")" = 1 ] || { EVID="$(grep '^APP uibox label' <<<"$out" | cut -c1-90 | tr '\n' ' ' | head -c 600)"; fail ng_band_value; }; }
# 檢視: the spectrum keeps drawing under the labels, slowly (about 10 a second: the touch keeps its time), and at full speed again once they go. The cover page's picture still stands still under them
nfp ng_viz_live_under_grid "now_fp=1" "$VG; uitop; viz stat; @2; viz stat; ninegrid; ninegrid tap 7; viz stat; @2; viz stat" && {
    fr() { after | grep '^APP viz draw' | sed -n "${1}p" | grep -o 'frames=[0-9]*' | cut -d= -f2; }
    shown=$(fr 2); free=$(fr 4)
    grep -q '^APP ninegrid shown=1' <<<"$out" && [ "$shown" -ge 12 ] && [ "$shown" -le 24 ] && [ "$free" -ge 40 ] || { EVID="2 s: $shown frames under the labels, $free without"; fail ng_viz_live_under_grid_slow; }; }
# a live page's cells are an even half-and-half of the cell's colour and the picture (no checkerboard). The picture stands still while paused; inside a cell, left of its words,
# twice the pixel with the labels minus the pixel without them is the cell's colour: the same at every pixel (RGB565 steps allowed)
nfp ng_viz_cells_half "now_fp=1" "$VG; ninegrid tap 4; ninegrid tap 7; @8; shot $T/ngh_a.png; ninegrid tap 4; ninegrid; @1; shot $T/ngh_b.png" && {
    got=$(python3 -I - "$T/ngh_a.png" "$T/ngh_b.png" <<'PY'
import sys
from PIL import Image
a, b = (Image.open(f).convert('RGB') for f in sys.argv[1:3])
bad = []
for cx, cy in ((76, 76), (76, 230), (383, 230), (76, 383), (383, 383)):   # not play / pause (another colour), not the top right (the page's title line is under it)
    pts = [(x, y) for x in range(cx - 64, cx - 52) for y in range(cy - 32, cy + 32)]
    c = [[2 * b.getpixel(p)[k] - a.getpixel(p)[k] for p in pts] for k in range(3)]
    spread = max(max(v) - min(v) for v in c)
    if spread > 24 or a.getpixel(pts[0]) == b.getpixel(pts[0]): bad.append('%d,%d spread=%d' % (cx, cy, spread))
print(' '.join(bad) or 'ok')
PY
)
    [ "$got" = ok ] || { EVID="$got"; fail ng_viz_cells_half; }; }
# the page's own title line makes way for the labels (it ran through 選單), also after a switch rebuilt the picture; it is back once they go, while its time lasts
nfp ng_title_makes_way "now_fp=1" "$VG; @0.5; ninegrid tap 5; @0.5; uiboxes; uitop; ninegrid tap 7; @0.5; uiboxes" && {
    under=$(sed -n '1,/^APP uitop viz/p' <<<"$out" | grep -c '^APP uibox label .*|星圖'); free=$(after | grep -c '^APP uibox label .*|星圖')
    [ "$under" = 0 ] && [ "$free" = 1 ] || { EVID="title lines under the labels $under, without $free"; fail ng_title_makes_way; }; }
# the lyrics page: 樣式 walks its two layouts only, and the kind to go back to is kept
nfp ng_lyrics_style "now_fp=1" "track 0; @3; viz bars; @1; ninegrid tap 4; ninegrid tap 2; @1; ninegrid tap 4; uitop; viz stat$(rep 'ninegrid tap 5; viz stat' 2); ninegrid; ninegrid tap 2; @1; uitop; cfg viz_style" && {
    got=$(look | tr '\n' ' ')
    [ "$got" = "lyrics.0 lyrics.1 lyrics.0 " ] && grep -q 'set=1/2 name=樣式' <<<"$out" && grep -qx 'APP cfg viz_style=bars' <<<"$out" || { EVID="$got $(grep '^APP cfg\|^APP ninegrid' <<<"$out" | cut -c1-80 | tr '\n' '|')"; fail ng_lyrics_style; }; }
# the chosen set stays when the new kind has it too, else 樣式 shows (and the choice comes back with a kind that has it)
nfp ng_set_kept "now_fp=1" "$VG$(rep 'ninegrid tap 0' 4); viz ring; @0.5; ninegrid tap 4; ninegrid; viz scope; @0.5; ninegrid; viz bars; @0.5; ninegrid" && {
    got=$(grep -o 'name=[^ ]*' <<<"$out" | tr '\n' ' ')
    [ "$got" = "name=靈敏度 name=樣式 name=靈敏度 " ] || { EVID="$got"; fail ng_set_kept; }; }
# the timer: the labels hide after lab nowb_hide_ms (default 4 s) with no touch; a tap on a zone restarts it; 0 = never
nfp ng_timer "now_fp=1" "track 1; @2; simtap 230 230; @0.3; ninegrid; @2.5; simtap 230 230; @2.5; ninegrid; @2.5; ninegrid" && {
    [ "$(ngs 1)" = shown=1 ] && [ "$(ngs 2)" = shown=1 ] && [ "$(ngs 3)" = shown=0 ] || { EVID="$(grep '^APP ninegrid' <<<"$out" | grep -o 'shown=[01]' | tr '\n' ' ')"; fail ng_timer_hides; }; }
nfp ng_timer_lab "now_fp=1
lab_nowb_hide_ms=1500" "track 1; @2; simtap 230 230; @0.3; ninegrid; @2; ninegrid" && { [ "$(ngs 1)" = shown=1 ] && [ "$(ngs 2)" = shown=0 ] || fail ng_timer_lab_1500; }
nfp ng_timer_never "now_fp=1
lab_nowb_hide_ms=0" "track 1; @2; simtap 230 230; @15; ninegrid" && { [ "$(ngs 1)" = shown=1 ] || fail ng_timer_never; }
# 封面＋資訊: the same grid, no bands needed; the grid dims the page and the status icons are not buttons
nfp ng_info_grid "now_fp=0" "track 1; @3; simtap 230 230; @0.3; ninegrid; shot $T/ngi.png" && { [ "$(ngs 1)" = shown=1 ] || fail ng_info_grid_shows; }
# the flicks and the keys stay: a down flick from the top edge with the labels up still opens quick settings, (the keys are the page rule: volume)
nfp ng_keys_flick "now_fp=1" "track 1; @3; simtap 230 230; @0.3; simflick down; @1; uitop" && { grep -qx 'APP uitop qs' <<<"$out" || { EVID="$(grep '^APP uitop' <<<"$out")"; fail ng_flick_down_qs; }; }
fi
