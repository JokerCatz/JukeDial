# Changelog

## 2026.12.08 — song search

Tried on both boards (round and FakePod) by the owner and over the console; the match speed on a 10,000-song library has not been measured on a board.
- Song search: the first row of the song list is now split, "Shuffle" on the left and a magnifier on the right. The magnifier opens a T9 keypad page that searches the songs of the folder shown (the whole library from the root): type zhuyin or pinyin letters, English mixed in is fine, polyphonic characters match every reading, Traditional and Simplified titles both match. A key pressed once stands for its whole group; pressing the same key again within a second picks one exact letter or mark (like an old phone). Matches on the title and the file name only (not the artist). Results come ten to a page, with no match count and a row that skips ten pages; best matches first (title starts with it, then a word or character starts with it, then anywhere inside).
- Both the full spelling ("xiaoyu") and the first sounds ("xy", or ㄒㄩ) find 小雨; "xu" does not (the first letter of 雨 is y).
- Tapping a result plays it and makes the whole library the play range: shuffle goes on shuffling the whole library, sequential continues with the next song in library order.
- New setting Settings > Display > "Search keypad": Auto (zhuyin for Traditional Chinese, letters otherwise), Zhuyin, Pinyin letters. In the page, the key at the bottom middle switches between the pads for that visit.
- The UI font gains the 37 zhuyin marks and two icons (magnifier, backspace). It comes with the fonts built into the image; **a card that holds its own copy of the fonts in `_player/fonts/` must get the new `ui-tc.ttf` (or delete the copy), or the zhuyin keys show as missing glyphs.**
- Reading table: from the Unicode Unihan database (Unicode License v3, listed in THIRD_PARTY_NOTICES.md), about 100 KB of flash, nothing in RAM.
- The TF card pack is unchanged: keep the card pack from 2026.12.01.

## 2026.12.07 — USB DAC heard on a board, deep sleep on the round board

Tested on the host and in the simulator. On boards: the USB DAC (square board, an asynchronous USB Audio Class 2 dongle, sound heard), the new screens on the square board, and one deep sleep and knob wake of the round board:
- USB DAC: the first dongle played on a board (square board, MOONDROP asynchronous UAC2 dongle). Three fixes taken from a sibling project that tested more dongles: the dongle is now told to switch to its streaming setting (SET_INTERFACE) and back to idle on stop (without it some dongles stop answering until power is cut), dongles whose streaming setting has a feedback endpoint (asynchronous ones) are accepted, and the USB FIFO is sized for endpoints of 776 bytes. A 16-bit setting now gets rounded, dithered samples instead of truncated ones (24-bit sources on a 16-bit-only dongle); a 32-bit setting ranks above 16-bit. Still not done: the asynchronous feedback is not read (fed at the nominal rate), so long playback may drift.
- Device info page: a "USB dongle" line (not detected / name, bit depth, rates / attached but not usable and why) and a row to detect it again by hand (the dongle is otherwise looked for only when the host reports a new device).
- The wired output is now named "Wired 3.5 mm" (device info, quick settings, settings page); quick settings names the USB DAC when it plays (it said wired output).
- New screen when a computer or powered splitter is plugged into the drive side: a ring with Enter USB mode (the centre says what it will offer: drive, sound card, keys), Help (what each function is and where the mix is changed) and Close. Before, only "switch to USB drive" and "close".
- Round board: auto deep sleep. The setting "Auto sleep" (the FakePod's auto power-off setting: off / 10 / 30 / 60 min, default 30) puts the board into deep sleep after the idle time, only on battery with nothing plugged in and nothing playing; any turn of the knob wakes it (a normal start; the place is saved). Tried once on the board (sleep and wake by the knob). Not measured: the current while asleep (the haptic driver, DAC and card stay powered), the timer itself, both turn directions. The round board uses 9.4 KB more internal RAM for IDF's sleep code.

The TF card pack is unchanged: keep the card pack from 2026.12.01.

## 2026.12.06 — device info page, headphone impedance (FakePod)

Tested on the host and in the simulator; the page and the measurement were also tried on a FakePod (not on the round board):
- New 裝置資訊 (device info) page: the first row of Settings > 系統 (System), and the last row of the playing details page. It shows the device's values as they are, with no verdicts, only unit conversions: model, firmware, content pack, chip; battery and power; screen; sound output, volume and what is playing; Bluetooth; Wi-Fi (no network name, no MAC address); card capacity and free space; memory; flash and partitions; uptime and CPU clock; sensors and peripherals. Only what the board has is listed. Most values refresh every 2 seconds, the card and the clock chip every 10 seconds; nothing is stored.
- FakePod: headphone DC impedance on the device info page. Tap twice to measure; the headphone amplifier has to be off, so playback pauses for about 2 seconds and then plays on (take the headphones off first). Each channel shows the value the CS43131 measured, to 1/8 Ω; its range is 8-1200 Ω and its datasheet accuracy ±10 %, ±1 Ω. Outside the range (also with nothing plugged in) it says so; with Bluetooth, the USB DAC or the broadcast as the output it is not measured. The result stays on the page only.
- The values the status report, the console, the diagnostics log and the crash line give (memory, Wi-Fi, battery and others) now come from the same readers as the page, so one value reads the same everywhere.
- The UI font (ui-tc.ttf) gains the ± sign.

- USB DAC output (new, NOT yet tried on either board; tested on the host and in the simulator): a USB-C DAC dongle (USB Audio Class 2, high speed) on the OTG side of the port becomes the output; the last connected output wins (headset or dongle), unplugging the dongle while it plays pauses, the dongle keeps its own volume (always the player's own volume), 24-bit and the native rate up to what the stream can carry. Neither board powers its USB port, so a bus-powered dongle needs a powered OTG adapter that keeps the charging lines and the data lines separate (an adapter that joins both data pairs makes the player think a computer is attached). Asynchronous dongles are fed at the nominal rate (their feedback is not read yet), which may give a rare small click.

The TF card pack is unchanged (it carries no fonts): keep the card pack from 2026.12.01. The ± sign comes with the firmware image's built-in fonts. Only a card that holds its own copy of the fonts in `_player/fonts/` (put there by hand) shows ± as a missing glyph: replace those files with the ones from `fonts/` or delete them to use the built-in fonts.

## 2026.12.05 — fixes from the third user report

Tested on the host and in the simulator only (not yet on the boards); the TF card pack is unchanged (keep the one from 2026.12.01):
- Music is found in any folder on the card, at any depth, and directly in the card root. Before, only the `export` folder was read, so a top-level `Music` folder never showed up. The folders `export`, `music` (any case), `音乐` and `音樂` are shown merged at the top of the library. Device and content folders (`_player`, photos, lists, vocab, chiptune, fortune, instrument) and system folders are not read. The library index is rebuilt once after the update.
- WAV files show title, artist, album, date and track from their LIST/INFO tags and from an embedded ID3 tag, including its cover.
- The lyrics page also reads lyrics embedded in the song (MP3 USLT, FLAC/Ogg LYRICS, M4A ©lyr) when there is no `.lrc` file; the `.lrc` file still wins. Embedded lyrics without time tags show a message instead of "no lyrics".
- New setting "volume change per knob step" (1-5, default 1; it was fixed at 2).
- Headphone volume sync (AVRCP absolute volume) is now off by default and moved to the web tool's advanced settings; a saved choice is kept.
- Fixed a possible out-of-bounds read on FLAC/Ogg files with a damaged comment header.

## 2026.12.04 — fixes from the second user reports (diagnostics logs)

Fixed, tested on the host and in the simulator only (not yet confirmed with the reporters' headsets):
- Bluetooth AAC on headphones with a small packet size (A9 Ultra): 2026.12.01 still dropped 4-8 % of the audio, because the encoder makes some frames up to 1.5 times the average. The AAC bit rate now leaves that room (144 kbps on such headphones, 218 kbps on most others) and steps down by itself if a frame still does not fit; if it still does not fit at the encoder's lowest rate, the player leaves AAC for that headset until the next start (SBC or another codec).
- LDAC on headphones whose packet size is exactly LDAC's minimum (Comfo CC) was refused with "MTU too small": the check counted the packet headers twice. It now streams LDAC.
- FakePod, spectrum page: the nine-grid's cells are plain half see-through again instead of a checkerboard (about 15 KB less PSRAM).
- The Simplified Chinese help of the nine-grid was out of date in 2026.12.01; it now matches the other two languages.

Diagnostics log: it also says why a headset connection ended, the AAC bit rate in use and the largest AAC frame.

The TF card pack is unchanged: keep the card from 2026.12.01 (its `pack.txt` still says 2026.12.01; that is expected).

Not resolved: noise on the wired output while charging over USB (cause unknown), part of the spectrum missing on one FakePod (not reproduced). After a start-up, a headset that is not on yet takes up to a minute to be found (it retries 3, 6, 12 ... s apart); the log now records why each try ended. The playing position is still not kept across a power-off.

## 2026.12.01 — fixes from the first user reports

Fixed, tested in the simulator and on the host only (not yet confirmed on a device with the reporter's headset or phone):
- Bluetooth headphones with a small packet size could play almost nothing over AAC: the AAC bit rate now fits one packet, and a frame that still does not fit is dropped at playing speed.
- Speaker mode with a phone that sends its lyrics as the song title: the playing page no longer rebuilds for every line, and the spectrum page no longer pauses for 1.5 s at every line.
- The released images had no icon font (ui-icon.ttf): the built-in font pack now holds all four UI fonts.
- The "no TF card" warning now says what to try when a card is in but not read (FakePod: power off fully, re-insert, power on; round board: switch off and on). A card that stopped responding is not cleared by a reboot.
- FakePod, spectrum page: after picking a style, one upward swipe now closes every menu and the page stays with the new style (it used to take two swipes, and the second one went back to the cover). Next page of the nine-grid goes back to the cover. The round board is unchanged.
- FakePod, spectrum page: the nine-grid now reaches every look. Its sets are Style (every variation of every kind, 18, more with chip music), Colour band, Colouring (with or without the falling caps), Bar width, the ring's Layout, Sensitivity, Size and Play mode; only the sets that change the picture on screen are offered, and the strip above the middle row says the current value. The spectrum keeps moving under the labels (about 10 pictures a second) and the cells are a checkerboard it shows through. The style ring stays the way to set one thing directly. The cover page and the round board are unchanged.

New:
- Speaker mode lyrics: on the lyrics page, the lines the phone sends as the song title are shown as lyrics, the current one in the middle and earlier ones above it; the artist field heads the page. A phone without this "car lyrics" function shows the song title there. The next line cannot be shown (the phone does not send it).
- FakePod: the page chosen with the nine-grid's next-page cell (spectrum, lyrics or cover) is remembered for the next play and the next start. The full-cover page shows one small line with the format, bit depth and sample rate (local files).
- A diagnostics log for problems that only show on a user's device (Settings, Advanced, off by default): it goes to `_player/logs/diag.txt` on the card (and the serial port): the player and output state, the FakePod's power chip registers (read only), the headset's codec negotiation and, while LDAC or aptX streams, what was sent, lost and not sent (every 30 s and at the end), a summary of the spectrum page (the highest level of each band, the left and right input levels, the area redrawn), and the file names of local songs. No Bluetooth addresses or device names, no phone titles or lyrics, no Wi-Fi data. The card is written about once a minute at most (a pause or stop may write sooner, never within 10 s).

Not resolved: noise on the wired output while charging over USB (cause unknown), part of the spectrum missing on one FakePod (not reproduced), a headset that reports "MTU too small" for LDAC (waiting for its log). The playing position is still not kept across a power-off.

## 2026.11.22 — first public release

JukeDial is a pocket music player and desk gadget for the ESP32-S31 (ESP-IDF v6.1, LVGL 9.5). Versions are dates (`version.txt`).

### Boards
- **Round board JC3636F118** (360 x 360 touch screen, knob, haptics, LED ring): supported. This is the board the release is tested on.
- **Fake Pod Nano Pro** (called FakePod below; 460 x 460 square screen, two keys, AXP2101, CS43131 DAC): experimental. Flashed by hand with esptool or by the web tool once published; several of its functions have been written without the hardware at hand and are not all verified (see below).

### Music
- Local music from a TF card (FAT32 or exFAT, MBR) with covers, lyrics, speed 0.75x to 2x with pitch kept, crossfade, gapless playback, ReplayGain, spectrum pages.
- Formats: MP3, FLAC, Ogg Vorbis / Opus, M4A (AAC, ALAC), Musepack, TTA, WAV, AIFF; chip, tracker and game music (SID, AHX / HVL, AdLib families, tracker modules, NSF / VGM / GBS and more, PICO-8 carts).
- Internet radio over http and https; a broadcast-radio mode that sends a station out over Auracast.
- Effect apps (filters) with a fixed chain order and a limiter at the end.

### Audio output
- Wired DAC up to 384 kHz (the ceiling is a setting). Round board: software volume (the PCM5102A has no volume control). FakePod: CS43131 hardware volume, passthrough from 32 kHz, 16 to 32 kHz upsampled.
- Bluetooth headphones: SBC, AAC, aptX, aptX HD, LDAC (with a bit-rate setting and automatic fallback); speaker mode (phone to player); Auracast broadcast and listen.
- A volume per output (wired, each pair of headphones by address, speaker mode). A Details page says what was done to the sound and why.

### Apps and interface
- Clock, alarm, pomodoro, drink reminder, habits, manual time setting; white noise, ambient scenes, breathing.
- Fifteen games, toys, a tuner, an instrument app (pads, loops, chip and FM voices, kits).
- Touch gestures; knob on the round board, two keys on FakePod; three languages (Traditional Chinese, Simplified Chinese, English); ten colour themes; icons on every menu cell; a boot picture per start mode.
- Memory-card diagnostics and a card format helper that only works after a failed mount, behind several confirmations.

### External mode
- The player becomes a USB drive, a USB sound card, or a USB / Bluetooth media-key pad (a clean reboot into each mode).

### Web tool
- A browser tool (Chrome or Edge, Web Serial) for settings, station lists, library fonts and flashing. It is not published yet; `tools/web/serve.sh` runs it locally.

### Safety
- Boot-loop protection with a safe mode; crash lines with the build identifier; flash targets refuse unnamed ports and a missing flash backup.

### Known limitations
- Most of the human test checklist has not been done by a person yet: listening, phones and headphones, USB hosts, long runs, crashes and power.
- **USB drive mode:** the protections for the card (release on every exit path, release when the host disappears, the reconnect cell, honest mount-failure reasons) have not been verified on a board. Compatibility of the combined USB device with different operating systems is untested.
- **No seek:** there is no fast-forward or jump inside a track; the progress bar only shows the position. Long podcasts or audiobooks start from the beginning or from the resume position.
- **FakePod:** the headphone-detect line is not wired on the board (reads "plugged" in both states), so headphone status is unreliable; a `power pmu read failed` line appears at boot; screen start-up, battery fusion, auto power-off, low-battery and charging screens, OLED blanking, two-key download mode and square-screen spectrum frame rate are written but not verified; the `lcd_mhz` setting and the 1.73 V output level are experimental; above 96 kHz a pause can drop up to 250 ms; toy sounds are silent while paused; a 384 kHz FLAC with 32768-sample blocks is halved to 96 kHz; the boot screen was garbled in some boots before a fix (0 of 18 after).
- **Wired inline remote** (buttons on the headphone cable) is not supported.
- **Round board:** no battery chip (voltage by ADC only), no real-time clock (the time comes from the network or is set by hand, and is lost at power-off), no hardware volume.
- **Crossfade** works between tracks of the same sample rate only; a manual skip or a rate change (44.1 / 48 kHz) switches directly.
- **LDAC** only in headphones mode (not for Auracast); LDAC and aptX only at 44.1 / 48 kHz. LDAC and aptX are for personal, non-commercial use and are not certified by Sony or Qualcomm; aptX involves patents (`LICENSING.md`).
- **Auracast:** Wi-Fi is off while the full player broadcasts.
- **Radio:** https relies on TLS in external RAM and a few old Shoutcast stations do not connect.
- **Files:** files of 2 GiB or more are skipped; GPT-partitioned cards do not mount; albums do not show progressive JPEG, progressive PNG or HEIC.
- **Not included:** playlists, `.eq` import, WavPack, APE, CUE, DSD, AirPlay.
- **Experimental:** the CPU clock switching setting has only been tried on a bench board; it has not been tested with a live A2DP link, native USB or heavy load.
- **Web tool:** needs desktop Chrome or Edge; the hosted address is not decided.
- **Fonts:** the font files are not in the repository; the firmware's font partition needs the font pack from a release (without it, glyphs are missing or fall back).
- **Memory:** the default image has no spare internal RAM; new features must use external RAM.
