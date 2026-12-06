# SPDX-License-Identifier: LGPL-2.1-or-later
# --- 歌曲搜尋 / song search (2026-12-06, app/main/ui/scr_search.c; engine components/player_core/src/pc_search.c, host test test_search): the song tree's first row is split, its
# magnifier opens the search page over the level shown; the zhuyin pad and the pinyin letter pad, multi-tap, backspace and its hold, the results, a tap plays the song with the whole
# library as the pool and opens the playing page. The fixture is the usual one plus a folder 搜尋測試 of untagged songs (title = file name: traditional, simplified, English, mixed);
# it is made per case and rescanned, so no other test's track numbers move. The repo fonts are linked in (the zhuyin marks and the icons need them).
# The round part runs in make sim-test; the FakePod part only from sim/test_fp.sh (SEARCH_FP=1, $SIM is the square simulator there).
# SEARCH_SHOTS=<dir>: the screenshots are copied there for a look (otherwise they live and die in $T).
srchfresh() {
    rm -rf "$T/fix"; cp -r sim/fixture "$T/fix"; mkdir -p "$T/fix/_player" "$T/fix/export/搜尋測試"   # (not fresh(): sim/test_fp.sh has no helpers)
    [ -d fonts ] && ln -s "$PWD/fonts" "$T/fix/_player/fonts"
    local n; for n in "中國人" "中华民族" "月亮代表我的心" "Real Time" "Time After Time" "晴天 Sunny Day" "小幸運" "2046"; do cp "$T/fix/export/紙飛機工廠/04_untitled_demo.mp3" "$T/fix/export/搜尋測試/$n.mp3"; done
}
srows() { awk '/^APP search view=results/{k++; next} k && /^APP search row /{sub(/^APP search row [^ ]* /,""); print} /^APP search show end/{if(k) exit}' <<<"$1"; }   # the result rows of the first results "show" in $1 (icon stripped; the edit row first, 說明 last)
sq() { grep '^APP search view=' <<<"$out" | sed 's/.* query=\([^ ]*\) busy=.*/\1/' | tr '\n' '|'; }   # the query of every "search show"
sshot() { [ -n "$SEARCH_SHOTS" ] && mkdir -p "$SEARCH_SHOTS" && cp "$T/$1.png" "$SEARCH_SHOTS/" 2>/dev/null; true; }
SRCHPRE="screen on; vol 0; @0.5; scan; @0.3"

if [ -z "$SEARCH_FP" ]; then
# the entry: the music root's first row is split; a tap on its right part (the magnifier) opens the search over the whole library, the zhuyin pad first (繁中, setting Auto)
NOWFRESH=srchfresh nowrun search_entry "$SRCHPRE; uipush tracks-1; @0.5; uiboxes; shot $T/srch_tracks.png" && {
    bx=$(grep "^APP uibox button .*|$(printf '\xee\x90\xbc')\$" <<<"$out" | head -1 | awk '{print $4, $5, $6, $7}')
    sh=$(grep '^APP uibox button .*隨機' <<<"$out" | head -1 | awk '{print $4, $5, $6, $7}')
    if [ -z "$bx" ] || [ -z "$sh" ]; then EVID="magnifier '$bx' shuffle '$sh'"; fail search_split_row; else
        read -r x1 y1 x2 y2 <<<"$bx"; read -r a1 b1 a2 b2 <<<"$sh"
        { [ "$a2" -lt "$x1" ] && [ "$y1" = "$b1" ] && [ $((x2 - x1)) -ge 47 ]; } || { EVID="shuffle $sh magnifier $bx"; fail search_split_row_geometry; }
        # both corners of the magnifier inside the round glass (radius 180 around 180,180, 8 px margin)
        awk -v x="$x2" -v y="$y1" 'BEGIN { exit !((x - 180) ^ 2 + (y - 180) ^ 2 <= 172 ^ 2) }' || { EVID="$bx"; fail search_magnifier_on_glass; }
        NOWFRESH=srchfresh nowrun search_entry_tap "$SRCHPRE; uipush tracks-1; @0.5; simtap $(((x1 + x2) / 2)) $(((y1 + y2) / 2)); @0.5; uitop" && {
            grep -qx 'APP search open folder=-1 pad=zhuyin' <<<"$out" && grep -qx 'APP uitop search' <<<"$out" || { EVID="$(grep '^APP search open\|^APP uitop' <<<"$out" | tr '\n' '|')"; fail search_entry_opens; }; }
    fi
    sshot srch_tracks; }
# a folder level: the scope is that folder with its sub-folders (folder 0 is 夜航星圖: 中國人 of 搜尋測試 is outside it)
NOWFRESH=srchfresh nowrun search_folder_scope "$SRCHPRE; search open 0; @0.3; search key 4; @0.2; search key 11; @0.3; search show" && {
    grep -q '^APP search open folder=0 ' <<<"$out" && ! grep -q '^APP search row .*中國人$' <<<"$out" || { EVID="$(grep '^APP search open\|^APP search row' <<<"$out" | tr '\n' '|')"; fail search_folder_scope; }; }
# the zhuyin pad: ㄓ ㄍ ㄖ (the first sound of 中 國 人: keys 4 2 4) finds 中國人 and not 中华民族; the query line shows the keys' marks; the pad labels are the zhuyin groups
NOWFRESH=srchfresh nowrun search_zhuyin "$SRCHPRE; search open; @0.3; search show; search key 4; search key 2; search key 4; @0.2; search show; shot $T/srch_kp_zy.png; search key 11; @0.3; search show; shot $T/srch_res.png" && {
    grep -qx 'APP search keylabel 0 ㄅㄆ/ㄇㄈ' <<<"$out" && grep -qx 'APP search keylabel 8 ㄞㄟㄠ/ㄡ…ㄦ' <<<"$out" && grep -qx 'APP search keylabel 10 ABC' <<<"$out" || { EVID="$(grep '^APP search keylabel' <<<"$out" | head -12 | tr '\n' '|')"; fail search_zhuyin_labels; }
    [ "$(sq)" = "|ㄓㄍㄓ|ㄓㄍㄓ|" ] || { EVID="$(sq)"; fail search_zhuyin_query; }
    r=$(srows "$out")
    grep -qx '中國人' <<<"$r" && ! grep -qx '中华民族' <<<"$r" && [ "$(tail -1 <<<"$r")" = "說明" ] || { EVID="$(tr '\n' '|' <<<"$r")"; fail search_zhuyin_results; }
    ! grep -q '^APP search .*[0-9]\+ 首\|songs' <<<"$(grep '^APP search row' <<<"$out")" || fail search_no_count_shown
    for f in srch_kp_zy srch_res; do grep -qx "SIM shot $T/$f.png 360x360" <<<"$out" || fail "search_shot_$f"; sshot $f; done; }
# the letter pad by the setting (search_pad=2): z h o n g h u a (keys 9 4 6 6 4 4 8 2; the same key twice waits out the multi-tap) finds 中华民族, not 中國人
NOWCFG="search_pad=2" NOWFRESH=srchfresh nowrun search_pinyin "$SRCHPRE; search open; @0.3; search show; search key 8; search key 3; search key 5; @1.1; search key 5; search key 3; @1.1; search key 3; search key 7; search key 1; @0.2; shot $T/srch_kp_abc.png; search key 11; @0.3; search show" && {
    grep -q '^APP search open folder=-1 pad=letter$' <<<"$out" && grep -qx 'APP search keylabel 10 ㄅㄆ' <<<"$out" && grep -qx 'APP search keylabel 1 2/abc' <<<"$out" && grep -qx 'APP search keylabel 0 0 1' <<<"$out" || { EVID="$(grep '^APP search open\|^APP search keylabel' <<<"$out" | head -13 | tr '\n' '|')"; fail search_pinyin_pad; }
    r=$(srows "$out")
    grep -qx '中华民族' <<<"$r" && ! grep -qx '中國人' <<<"$r" || { EVID="$(tr '\n' '|' <<<"$r")"; fail search_pinyin_results; }
    grep -qx "SIM shot $T/srch_kp_abc.png 360x360" <<<"$out" && sshot srch_kp_abc; }
# English and the order: "time" (8 4 6 3) puts Time After Time (from the start) before Real Time (from a word start); the switch key goes to the letter pad
NOWFRESH=srchfresh nowrun search_english "$SRCHPRE; search open; @0.3; search key 10; search key 7; search key 3; search key 5; search key 2; search key 11; @0.3; search show" && {
    [ "$(srows "$out" | grep 'Time After Time\|Real Time' | tr '\n' '|')" = "Time After Time|Real Time|" ] || { EVID="$(srows "$out" | tr '\n' '|')"; fail search_english_order; }; }
# the first letters of the words: "rt" (7 8) finds Real Time
NOWCFG="search_pad=2" NOWFRESH=srchfresh nowrun search_english_initials "$SRCHPRE; search open; @0.3; search key 6; search key 7; search key 11; @0.3; search show" && {
    srows "$out" | grep -qx 'Real Time' || { EVID="$(srows "$out" | tr '\n' '|')"; fail search_english_initials; }; }
# multi-tap: key 2 three times quickly = "b" (class, a, b); a second later key 2 again is a new class; backspace deletes one, the hold clears all
NOWCFG="search_pad=2" NOWFRESH=srchfresh nowrun search_multitap "$SRCHPRE; search open; @0.3; search key 1; search key 1; search key 1; search show; @1.1; search key 1; search show; search key 9; search show; search key 3; search key 3; search hold; search show; search key 1; search key 1; search key 1; search key 1; search key 1; search show" && {   # the fifth press is the key's digit, exact
    [ "$(sq)" = "b|b2|b||2|" ] || { EVID="$(sq)"; fail search_multitap; }; }
# the whole cycle of a key ends at its class again: key 2 = class, a, b, c, 2, class
NOWCFG="search_pad=2" NOWFRESH=srchfresh nowrun search_multitap_wrap "$SRCHPRE; search open; @0.3; search key 1; search key 1; search key 1; search key 1; search key 1; search key 1; search show" && {
    [ "$(sq)" = "2|" ] || { EVID="$(sq)"; fail search_multitap_wrap; }; }
# a tap on a result plays it with the whole library as the pool, leaves the search and the song list, opens the playing page; Back from the results is the keypad, from the keypad it leaves
NOWFRESH=srchfresh nowrun search_play "$SRCHPRE; uipush tracks-1; @0.3; search open; @0.3; search key 4; search key 2; search key 4; search key 11; @0.3; search back; search show; search key 11; @0.3; search tap 0; @1; uitop; uistack; mp3 st" && {
    t=$(grep '^APP search play ' <<<"$out" | sed 's/^APP search play //')
    [ -n "$t" ] && grep -q "^APP track idx=$t .*title=中國人" <<<"$out" || { EVID="play=$t $(grep '^APP track idx' <<<"$out" | tr '\n' '|')"; fail search_play_track; }
    grep -q '^APP search view=keypad .*query=ㄓㄍㄓ' <<<"$out" || { EVID="$(sq)"; fail search_back_to_keypad; }
    [ "$(grep '^APP uitop' <<<"$out" | tail -1)" = "APP uitop now" ] && ! grep '^APP uistack' <<<"$out" | tail -1 | grep -q 'search\|tracks' || { EVID="$(grep '^APP uitop\|^APP uistack' <<<"$out" | tr '\n' '|')"; fail search_play_opens_now; }; }
NOWFRESH=srchfresh nowrun search_back_leaves "$SRCHPRE; uipush tracks-1; @0.3; search open; @0.3; search back; @0.3; uitop" && {
    [ "$(grep '^APP uitop' <<<"$out" | tail -1)" = "APP uitop tracks" ] || { EVID="$(grep '^APP uitop' <<<"$out" | tr '\n' '|')"; fail search_back_leaves; }; }
# a large scope (5000 songs, the fake index of make lib-stress) is scanned in slices: the page answers while it runs (busy right after the key), the results come when it ends
bigfresh() { fresh; python3 tools/gen/make_fake_library.py "$T/fix/_player/index/library.bin" --tracks 5000 --folders 40 --seed 7 >/dev/null; }
NOWFRESH=bigfresh nowrun search_sliced "screen on; vol 0; @0.5; search open; @0.3; search key 10; search key 3; search show; search key 11; search show; @0.5; search show" && {
    [ "$(grep '^APP search view=' <<<"$out" | sed 's/.* busy=\([01]\) .*/\1/' | tr '\n' ' ')" = "1 1 0 " ] || { EVID="$(grep '^APP search view=' <<<"$out" | tr '\n' '|')"; fail search_sliced_busy; }
    grep -q '^APP search note \(搜尋中…\|Searching…\)$' <<<"$out" && grep -q '^APP search done n=[1-9]' <<<"$out" || { EVID="$(grep '^APP search note\|^APP search done' <<<"$out" | tr '\n' '|')"; fail search_sliced_note_then_done; }; }
# the setting: Settings > Display, last row, three values (Auto, Zhuyin, Pinyin letters); the help entry opens
NOWFRESH=srchfresh nowrun search_setting "screen on; @0.5; setui; @0.3; settings group display; settings rows; settings key searchpad; settings key searchpad; settings rows; help open search; @0.3; uitop" && {
    [ "$(grep '^APP settings row=' <<<"$out" | grep '搜尋鍵盤' | sed 's/.*搜尋鍵盤//' | tr '\n' '|')" = ": 自動|: 注音|" ] || { EVID="$(grep '^APP settings row=' <<<"$out" | tail -3 | tr '\n' '|')"; fail search_setting_row; }
    [ "$(awk '/^APP settings rows=/{k++} k==1 && /^APP settings row=/{l=$0} END{print l}' <<<"$out")" = "$(grep -m1 '^APP settings row=.*搜尋鍵盤' <<<"$out")" ] || fail search_setting_last_in_display
    [ "$(grep '^APP uitop' <<<"$out" | tail -1)" = "APP uitop explain" ] || { EVID="$(grep '^APP uitop' <<<"$out")"; fail search_help_opens; }; }
fi

if [ -n "$SEARCH_FP" ]; then
sfp() {   # <check> <commands>: the search fixture, the square simulator; sets out; a sanitizer line or an "APP ui leak" fails the check
    [ -n "$CASE" ] && ! [[ $1 =~ $CASE ]] && return 1
    srchfresh
    out=$(SIM_FP=1 $SIM --headless --root "$T/fix" --cmd "$SRCHPRE; $2" 2>&1); local rc=$?
    if [ $rc != 0 ] || grep -q 'Sanitizer\|runtime error\|^APP ui leak' <<<"$out"; then
        EVID="rc=$rc $(grep -m3 'ERROR: AddressSanitizer\|^SUMMARY\|runtime error\|^APP ui leak' <<<"$out" | tr '\n' ' ')"; fail "$1"; return 1
    fi
}
sfp search_fp "uipush tracks-1; @0.5; uiboxes; shot $T/srch_fp_tracks.png; search open; @0.3; search key 4; search key 2; search key 4; @0.2; shot $T/srch_fp_kp.png; search key 11; @0.5; search show; shot $T/srch_fp_res.png; search tap 0; @1; uitop" && {
    grep -q "^APP uibox button .*|$(printf '\xee\x90\xbc')\$" <<<"$out" || fail search_fp_split_row
    grep -qx '中國人' <<<"$(srows "$out")" || { EVID="$(srows "$out" | tr '\n' '|')"; fail search_fp_results; }
    grep -q '^APP track idx=.*title=中國人' <<<"$out" && [ "$(grep '^APP uitop' <<<"$out" | tail -1)" = "APP uitop now" ] || { EVID="$(grep '^APP track idx\|^APP uitop' <<<"$out" | tr '\n' '|')"; fail search_fp_play; }
    for f in srch_fp_tracks srch_fp_kp srch_fp_res; do grep -qx "SIM shot $T/$f.png 460x460" <<<"$out" || fail "search_fp_shot_$f"; sshot $f; done; }
fi
