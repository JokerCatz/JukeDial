# SPDX-License-Identifier: LGPL-2.1-or-later
# The diagnostics record (setting 診斷記錄, app/main/diag_svc.h): off by default and then nothing is written; on after two taps; the card is written rarely.
DIAGF() { echo "$T/fix/_player/logs/diag.txt"; }
nowrun diag_off_writes_nothing "screen on; vol 0; track 3; @3; viz bars; @65; stop; @15" && {
    { [ ! -e "$(DIAGF)" ] && ! grep -q '^APP diag ' <<<"$out"; } || { EVID="$(grep -m3 '^APP diag' <<<"$out")"; fail diag_off_writes_nothing_file; }; }
nowrun diag_two_taps "screen on; vol 0; setui; @0.3; settings key diag; @0.3; cfg diag; settings key diag; @0.3; cfg diag" && {
    [ "$(grep '^APP cfg diag' <<<"$out" | tr '\n' ' ')" = "APP cfg diag= APP cfg diag=1 " ] || { EVID="$(grep '^APP cfg diag' <<<"$out" | tr '\n' '|')"; fail diag_two_taps_enable; }; }
# a song with the spectrum page up, then back to the cover and pause (two taps): the file name (not the path), the summary; one write for the pause, no earlier than 10 s
NOWCFG="diag=1" nowrun diag_pause_summary "screen on; vol 0; track 3; @3; viz bars; @9; back; @0.5; $NOWMENU; $PAUSE; @3" && {
    f=$(DIAGF)
    { [ -s "$f" ] && grep -q ' viz why=leave kind=bars .*frames=[1-9]' "$f" && grep -q ' stat .* state=5 ' "$f" && grep -q ' viz peak_db(band0..31,40Hz..16kHz) -[0-9]' "$f" && grep -q ' viz bands signal=.* above_floor=.* redraw_x=.* lcd_err=0' "$f" && grep -q ' viz in peak L=-6 R=-12 (L+R)/2=-18 dBFS' "$f"; } || { EVID="$(grep -a viz "$f" 2>/dev/null | head -4 | tr '\n' '|')"; fail diag_pause_summary_lines; }
    { grep -q ' song=1 file=[^/]* fmt=' "$f" && ! grep -q '/sdcard\|/music/' "$f"; } || { EVID="$(grep -a ' song=' "$f" 2>/dev/null)"; fail diag_pause_summary_song; }
    [ "$(grep -c '^APP diag write ' <<<"$out")" = 1 ] || { EVID="$(grep -c '^APP diag write ' <<<"$out") writes"; fail diag_pause_summary_one_write; }; }
# five minutes of playing with pause / resume every 3 s for the first minute: writes stay rare (never within 10 s of each other)
PAUSES=$(for i in $(seq 10); do printf '%s; %s; @3; ' "$NOWMENU" "$PAUSE"; done)
NOWCFG="diag=1" nowrun diag_write_rate "screen on; vol 0; track 3; @3; $PAUSES @60; @60" && {
    n=$(grep -c '^APP diag write ' <<<"$out")
    { [ "$n" -ge 1 ] && [ "$n" -le 9 ]; } || { EVID="$n writes in about three minutes"; fail diag_write_rate_rare; }; }
# a phone's titles are not recorded
SIM_STATE="bt=connected" NOWCFG="diag=1" nowrun diag_no_phone_titles "screen on; @0.5; vol 0; simbt stream; uipush now; @0.5; simbtmeta artist Secret Artist; simbtmeta title Secret Lyric; @0.8; viz bars; @35; simbtmeta title Secret Two; @35; diag" && {
    f=$(DIAGF)
    { [ -s "$f" ] && grep -q ' viz why=30s ' "$f" && ! grep -qi 'secret' "$f"; } || { EVID="$(grep -ai 'secret\|why=' "$f" 2>/dev/null | head -3 | tr '\n' '|')"; fail diag_no_phone_titles_file; }; }
