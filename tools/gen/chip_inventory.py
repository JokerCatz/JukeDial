#!/usr/bin/env python3
# SPDX-License-Identifier: LGPL-2.1-or-later
"""Inventory of chip / game music files: what we have, by format, system, game, author and sound chips.

  python3 tools/gen/chip_inventory.py DIR [DIR...] > inventory.tsv     scan (read-only), TSV on stdout
  python3 tools/gen/chip_inventory.py --out FILE DIR [DIR...]          same, written to FILE
  python3 tools/gen/chip_inventory.py --report inventory.tsv           markdown matrix (chips x files) from a TSV

Every input file is untrusted data: nothing is executed or imported from it, symbolic links are not followed, every read is capped
(MAXREAD, MAXVGM, gunzip output, zip member reads), every offset is bounds-checked, and a parser that fails costs only its own row.
Reads .zip archives too (names and member bytes only, never extracted to disk). Skips node_modules, .git, build, build-*, target.
Columns: root path size sha1 fixture format version system game game_from track author chips tracks secs playable note.
`playable` mirrors the firmware: components/player_core/src/pc_fmtreason.c (VGM chips GME cannot render are refused), pc_chipseq.c (tiers).
Read-only on its inputs; the TSV holds titles from your files: keep it out of git (.local/)."""
import argparse
import collections
import gzip
import hashlib
import os
import re
import stat
import sys
import zipfile
import zlib

MAXREAD = 4 << 20           # bytes read from any file
MAXVGM = 16 << 20           # VGM / VGZ: the GD3 tag sits at the end
MAXZIP_MEMBERS = 20000
SKIP_DIRS = {"node_modules", ".git", "target", "__pycache__"}
FIXTURE_RE = re.compile(r"(^|[/_.\-])(tests?|fixtures?|fuzz|corpus|seeds?|crashes|test-dev|testdata|regress)([/_.\-]|$)", re.I)
HERE = os.path.dirname(os.path.abspath(__file__))
CHIPSEQ = os.path.join(HERE, "..", "..", "components", "player_core", "src", "pc_chipseq.c")

COLS = ["root", "path", "size", "sha1", "fixture", "format", "version", "system", "game", "game_from", "track", "author", "chips",
        "tracks", "secs", "playable", "note"]


# ---------------------------------------------------------------- small helpers
def u16(d, o): return d[o] | d[o + 1] << 8 if 0 <= o and o + 2 <= len(d) else 0
def u32(d, o): return int.from_bytes(d[o:o + 4], "little") if 0 <= o and o + 4 <= len(d) else 0
def b16(d, o): return d[o] << 8 | d[o + 1] if 0 <= o and o + 2 <= len(d) else 0
def b32(d, o): return int.from_bytes(d[o:o + 4], "big") if 0 <= o and o + 4 <= len(d) else 0


def clean(s, cap=160):
    s = re.sub(r"[\x00-\x1f\x7f\t\r\n]+", " ", s if isinstance(s, str) else str(s))
    return re.sub(r" {2,}", " ", s).strip()[:cap]


def txt(b, encs=("utf-8", "cp932", "latin-1")):
    b = bytes(b).split(b"\0", 1)[0]
    for e in encs:
        try:
            return clean(b.decode(e))
        except UnicodeDecodeError:
            pass
    return clean(b.decode("latin-1", "replace"))


def cstr_at(d, o, maxlen=128):
    if not (0 <= o < len(d)):
        return ""
    return txt(d[o:o + maxlen])


def fixed(d, o, n):
    return txt(d[o:o + n]) if 0 <= o < len(d) else ""


def ver_bcd(v):
    return "%d.%02x" % (v >> 8, v & 0xFF)


# ---------------------------------------------------------------- system names
SYS_KEYS = [  # order matters: first match wins
    (("neo geo pocket", "ngp"), "Neo Geo Pocket"), (("wonderswan",), "WonderSwan"),
    (("game gear", "master system", "sg-1000", "sg1000", "mark iii", "sega mark"), "Sega Master System / Game Gear"),
    (("genesis", "mega drive", "megadrive", "mega-cd", "sega cd", "mega cd"), "Sega Genesis / Mega Drive"),
    (("saturn",), "Sega Saturn"), (("dreamcast",), "Sega Dreamcast"),
    (("super nintendo", "snes", "super famicom"), "SNES"), (("game boy advance", "gba"), "Game Boy Advance"),
    (("game boy", "gameboy"), "Game Boy"), (("nintendo ds", "nds"), "Nintendo DS"), (("nintendo 64", "n64"), "Nintendo 64"),
    (("famicom disk", "nes", "famicom", "nintendo entertainment"), "NES / Famicom"),
    (("pc engine", "turbografx", "pc-engine"), "PC Engine"), (("msx",), "MSX"), (("spectrum", "zx"), "ZX Spectrum"),
    (("amstrad", "cpc"), "Amstrad CPC"), (("atari st",), "Atari ST"), (("atari 8", "atari xl", "atari xe", "atari 800", "xl/xe"), "Atari 8-bit"),
    (("c64", "commodore 64"), "C64"), (("pc-98", "pc98", "pc-88", "pc88", "pc-80"), "NEC PC-98 / PC-88"), (("x68000", "x68k", "sharp x1"), "Sharp X68000 / X1"),
    (("bbc",), "BBC Micro"), (("playstation", "psx", "psf"), "PlayStation"), (("arcade", "cps", "neo geo", "neogeo", "capcom", "konami", "taito"), "Arcade / Neo Geo"),
    (("dos", "ibm pc", "adlib", "sound blaster"), "DOS / AdLib"),
]
FORMAT_SYS = {"NSF": "NES / Famicom", "NSFE": "NES / Famicom", "SPC": "SNES", "GBS": "Game Boy", "HES": "PC Engine", "KSS": "MSX",
              "AY": "ZX Spectrum", "SAP": "Atari 8-bit", "GYM": "Sega Genesis / Mega Drive", "SID": "C64", "YM": "Atari ST",
              "AHX": "Amiga (HivelyTracker)", "HVL": "Amiga (HivelyTracker)", "P8": "PICO-8", "SGC": "Sega Master System / Game Gear"}


def canon_system(text, fmt="", chips=""):
    t = (text or "").lower()
    for keys, name in SYS_KEYS:
        if any(k in t for k in keys):
            return name
    if fmt in FORMAT_SYS:
        return FORMAT_SYS[fmt]
    if fmt in ("VGM", "VGZ"):
        c = chips or ""
        if "YM2612" in c: return "Sega Genesis / Mega Drive"
        if "YM2151" in c or "YM2203" in c or "YM2608" in c or "YM2610" in c: return "Arcade / Neo Geo / PC-98 (FM)"
        if "SN76489" in c and "YM2413" in c: return "Sega Master System / Game Gear"
        if "YM3812" in c or "YMF262" in c: return "DOS / AdLib"
        if "SN76489" in c: return "Sega Master System / Game Gear"
        if "YM2413" in c: return "MSX / SMS FM (YM2413)"
    return clean(text) if text else "Unknown"


# ---------------------------------------------------------------- the firmware's own extension tiers
def load_tiers():
    """{ext: (opl_cell, xmp_cell)} from pc_chipseq.c FMT[]; {} when the repo file is not there."""
    try:
        with open(CHIPSEQ, "r", encoding="utf-8") as f:
            src = f.read(1 << 20)
    except OSError:
        return {}
    return {m.group(1): (int(m.group(2)), int(m.group(3))) for m in re.finditer(r'\{\s*"(\.[a-z0-9]+)"\s*,\s*(\d)\s*,\s*(\d)\s*\}', src)}


TIERS = load_tiers()
NATIVE_EXTS = {".nsf", ".nsfe", ".gbs", ".gym", ".hes", ".kss", ".sap", ".spc", ".vgm", ".vgz", ".ay", ".ahx", ".hvl", ".p8", ".ym", ".sid"}
UNPLAYED_EXTS = {".s98", ".gsf", ".minigsf", ".psf", ".minipsf", ".psf2", ".minipsf2", ".usf", ".miniusf", ".2sf", ".mini2sf", ".ssf", ".minissf",
                 ".dsf", ".minidsf", ".qsf", ".miniqsf", ".snsf", ".minisnsf", ".sgc", ".mdx", ".mus", ".vgm.gz", ".nsl", ".gbr", ".rsn"}
TRACKER_VERIFIED = {".mod", ".xm", ".s3m", ".it"}


# ---------------------------------------------------------------- VGM
VGM_CHIPS = [(0x0C, "SN76489"), (0x10, "YM2413"), (0x2C, "YM2612"), (0x30, "YM2151"), (0x38, "SegaPCM"), (0x40, "RF5C68"), (0x44, "YM2203"),
             (0x48, "YM2608"), (0x4C, "YM2610"), (0x50, "YM3812"), (0x54, "YM3526"), (0x58, "Y8950"), (0x5C, "YMF262"), (0x60, "YMF278B"),
             (0x64, "YMF271"), (0x68, "YMZ280B"), (0x6C, "RF5C164"), (0x70, "PWM"), (0x74, "AY8910"), (0x80, "GameBoy"), (0x84, "NES APU"),
             (0x88, "MultiPCM"), (0x8C, "uPD7759"), (0x90, "OKIM6258"), (0x98, "OKIM6295"), (0x9C, "K051649"), (0xA0, "K054539"),
             (0xA4, "HuC6280"), (0xA8, "C140"), (0xAC, "K053260"), (0xB0, "Pokey"), (0xB4, "QSound"), (0xB8, "SCSP"), (0xC0, "WonderSwan"),
             (0xC4, "VSU"), (0xC8, "SAA1099"), (0xCC, "ES5503"), (0xD0, "ES5506"), (0xD8, "X1-010"), (0xDC, "C352"), (0xE0, "GA20")]
FIRMWARE_VGM = {"SN76489", "YM2413", "YM2612"}          # Vgm_Emu renders these three (Vgm_Emu.cpp setup_fm)
# pc_fmtreason.c VGM_CHIPS: the chips the firmware refuses (the first three above are not in its list)
FIRMWARE_REFUSES = [n for o, n in VGM_CHIPS if n not in FIRMWARE_VGM]


def vgm_cmd_len(c):
    """Total length of a VGM command byte (VGM 1.71 spec); None = variable / end."""
    if c == 0x67: return None
    if c in (0x61,): return 3
    if c in (0x62, 0x63, 0x66) or 0x70 <= c <= 0x8F: return 1
    if c == 0x64: return 4
    if c == 0x68: return 12
    if c in (0x90, 0x91, 0x95): return 5
    if c == 0x92: return 6
    if c == 0x93: return 11
    if c == 0x94: return 2
    if 0x30 <= c <= 0x3F or c in (0x4F, 0x50): return 2
    if 0x40 <= c <= 0x4E or 0x51 <= c <= 0x5F or 0xA0 <= c <= 0xBF: return 3
    if 0xC0 <= c <= 0xDF: return 4
    if 0xE0 <= c <= 0xFF: return 5
    return 1


def vgm_scan(d, start):
    """First FM command and special-command flags from a bounded walk of the stream."""
    p, n, first_fm, special, steps = start, len(d), "", set(), 0
    while 0 <= p < n and steps < 400000:
        steps += 1
        c = d[p]
        if c == 0x66:
            break
        if c in (0x51, 0x52, 0x53, 0x54) and not first_fm:
            first_fm = {0x51: "YM2413", 0x52: "YM2612", 0x53: "YM2612", 0x54: "YM2151"}[c]
        if 0x90 <= c <= 0x95:
            special.add("dacstream")
        if c == 0x68:
            special.add("pcmram")
        if c == 0x67:
            if p + 7 > n: break
            p += 7 + (u32(d, p + 3) & 0x7FFFFFFF)
            continue
        p += vgm_cmd_len(c)
    return first_fm, special


def parse_gd3(d):
    off = u32(d, 0x14)
    if not off:
        return None
    p = 0x14 + off
    if p < 0 or p + 12 > len(d) or d[p:p + 4] != b"Gd3 ":
        return None
    size = min(u32(d, p + 8), 1 << 16)
    raw = d[p + 12:p + 12 + size]
    parts = raw.decode("utf-16-le", "replace").split("\0")
    parts += [""] * (11 - len(parts))
    return [clean(x) for x in parts[:11]]    # track en/jp, game en/jp, system en/jp, author en/jp, date, ripper, notes


def parse_vgm(d, fmt):
    r = {"format": fmt}
    ver = u32(d, 8)
    r["version"] = ver_bcd(ver)
    start = 0x34 + u32(d, 0x34) if ver >= 0x150 and u32(d, 0x34) else 0x40
    start = min(max(start, 0x40), len(d))
    chips, refused, seen = [], [], {}
    for off, name in VGM_CHIPS:
        if off + 4 > start:
            continue
        v = u32(d, off)
        clk = v & 0x3FFFFFFF
        if not clk:
            continue
        label = name + (" x2" if v & 0x40000000 else "")
        if name == "NES APU" and v & 0x80000000: label = "NES FDS" + (" x2" if v & 0x40000000 else "")
        if name == "YM2610" and v & 0x80000000: label = "YM2610B"
        if name == "K051649" and v & 0x80000000: label = "K052539"
        if name == "SN76489" and v & 0x80000000: label = "SN76489 T6W28"
        seen[name] = clk
        chips.append(label)
    fm_scan, special = vgm_scan(d, start) if len(d) > start else ("", set())
    if ver < 0x110 and "YM2413" in seen and fm_scan:       # pre-1.10 files keep the one FM clock in the YM2413 field (Vgm_Emu_Impl::update_fm_rates)
        chips = [fm_scan + (" x2" if c.endswith("x2") else "") if c.startswith("YM2413") else c for c in chips]
        seen[fm_scan] = seen.pop("YM2413")
        seen.pop("YM2413", None)
    # what the firmware does: refuse unless every chip is one of the three GME has (OPL2/OPL3-only goes to AdPlug)
    unsup = [n for n in seen if n not in FIRMWARE_VGM]
    if unsup and set(unsup) <= {"YM3812", "YMF262"}:
        r["playable"] = "yes (AdPlug OPL: %s)" % "+".join(unsup)
    elif unsup:
        r["playable"] = "refused: " + ", ".join(unsup)
    elif "YM2612" in seen and "YM2413" in seen:
        r["playable"] = "partial: YM2413 ignored (YM2612 wins)"
    elif not seen:
        r["playable"] = "yes (no chip clock: SN76489 default)"
    else:
        r["playable"] = "yes"
    notes = []
    if special:
        notes.append("uses " + "/".join(sorted(special)) + " commands (GME does not render them and re-reads their operands as commands)")
    if ver > 0x171:
        notes.append("version above 1.71")
    r["chips"] = ", ".join(chips)
    samples = u32(d, 0x18)
    if samples:
        r["secs"] = str(samples // 44100)
    gd3 = parse_gd3(d)
    if gd3:
        r["track"], r["game"], r["system_raw"], r["author"] = gd3[0] or gd3[1], gd3[2] or gd3[3], gd3[4] or gd3[5], gd3[6] or gd3[7]
        if gd3[8]: notes.append("date " + gd3[8])
    r["note"] = "; ".join(notes)
    return r


# ---------------------------------------------------------------- the other chip formats
NSF_CHIPS = [(0, "VRC6"), (1, "VRC7"), (2, "FDS"), (3, "MMC5"), (4, "N163"), (5, "Sunsoft 5B"), (6, "VT02+")]
NSF_UNSUPPORTED = 0xC0      # bits 6-7: Nsf_Emu.cpp warns "unsupported audio expansion hardware"


def nsf_chips(flags):
    c = ["NES APU"] + [n for b, n in NSF_CHIPS if flags >> b & 1]
    return ", ".join(c)


def parse_nsf(d):
    r = {"format": "NSF", "version": str(d[5]) if len(d) > 5 else ""}
    r["tracks"] = str(d[6]) if len(d) > 6 else ""
    r["game"], r["author"], r["note"] = fixed(d, 0x0E, 32), fixed(d, 0x2E, 32), "copyright " + fixed(d, 0x4E, 32)
    flags = d[0x7B] if len(d) > 0x7B else 0
    r["chips"] = nsf_chips(flags)
    r["playable"] = "partial: expansion bits 6-7 not emulated" if flags & NSF_UNSUPPORTED else "yes"
    if d[5:6] == b"\x02":
        r["note"] += "; NSF2 (GME 0.6.5 reads it as NSF1)"
    return r


def parse_nsfe(d):
    r = {"format": "NSFE"}
    p, flags, auth, labels = 4, 0, [], []
    n = len(d)
    for _ in range(64):
        if p + 8 > n: break
        ln, cid = u32(d, p), d[p + 4:p + 8]
        body = d[p + 8:p + 8 + min(ln, n)]
        if cid == b"INFO":
            flags = body[7] if len(body) > 7 else 0
            if len(body) > 8: r["tracks"] = str(body[8])
        elif cid == b"auth":
            auth = [txt(s) for s in body.split(b"\0")[:4]]
        elif cid == b"tlbl":
            labels = [txt(s) for s in body.split(b"\0")[:2]]
        elif cid == b"NEND":
            break
        p += 8 + ln
        if ln > n: break
    r["game"], r["author"] = (auth + ["", ""])[0], (auth + ["", ""])[1]
    r["track"] = labels[0] if labels else ""
    r["chips"] = nsf_chips(flags)
    r["playable"] = "partial: expansion bits 6-7 not emulated" if flags & NSF_UNSUPPORTED else "yes"
    return r


def parse_spc(d):
    r = {"format": "SPC", "chips": "SPC700 + S-DSP", "playable": "yes", "version": ""}
    if len(d) < 0x100:
        return r
    r["version"] = "0.%02d" % d[0x23] if d[0x23] < 100 else ""
    if d[0x23] == 26:         # ID666 present
        r["track"], r["game"] = fixed(d, 0x2E, 32), fixed(d, 0x4E, 32)
        # text ID666: 5 ASCII digits of fade time at 0xAC, artist at 0xB1; binary ID666: 4-byte fade, artist at 0xB0
        text_tag = all(c in b"0123456789\0 " for c in d[0xAC:0xB1])
        r["author"] = fixed(d, 0xB1 if text_tag else 0xB0, 32)
        r["note"] = ("dumper " + fixed(d, 0x6E, 16)) if fixed(d, 0x6E, 16) else ""
    return r


def parse_gbs(d):
    r = {"format": "GBS", "chips": "GB APU (DMG)", "playable": "yes", "version": str(d[3]) if len(d) > 3 else ""}
    r["tracks"] = str(d[4]) if len(d) > 4 else ""
    r["game"], r["author"] = fixed(d, 0x10, 32), fixed(d, 0x30, 32)
    r["note"] = "copyright " + fixed(d, 0x50, 32)
    return r


def parse_hes(d):
    return {"format": "HES", "chips": "HuC6280", "playable": "yes", "version": str(d[4]) if len(d) > 4 else "", "note": "no text tags in the HES header"}


def parse_kss(d):
    r = {"format": "KSS", "version": d[:4].decode("ascii", "replace")}
    fl = d[0x0F] if len(d) > 0x0F else 0
    chips = ["AY8910"]
    play = "yes"
    if fl & 0x01: chips.append("MSX-MUSIC (YM2413)")
    if fl & 0x02: chips.append("SN76489")
    if fl & 0x08:
        chips.append("MSX-AUDIO (Y8950)")
        play = "partial: MSX-AUDIO not emulated (silent)"
    r["chips"], r["playable"] = ", ".join(chips), play
    r["note"] = "no text tags; SCC use is not in the header; device flags %02x" % fl
    return r


def parse_ay(d):
    r = {"format": "AY", "chips": "AY8910", "playable": "yes", "version": d[8:9].hex() if len(d) > 8 else ""}
    r["system_raw"] = "ZX Spectrum"
    if d[:8] != b"ZXAYEMUL":
        r["playable"] = "no: type %s (only ZXAYEMUL)" % txt(d[:8])
    def rel(o):
        v = b16(d, o)
        v = v - 0x10000 if v & 0x8000 else v
        return o + v
    r["author"] = cstr_at(d, rel(12)) if len(d) > 14 else ""
    r["note"] = ("misc " + cstr_at(d, rel(14))) if len(d) > 16 and cstr_at(d, rel(14)) else ""
    if len(d) > 0x16:
        r["tracks"] = str(d[16] + 1)
        sp = rel(18)
        if 0 <= sp + 2 <= len(d) - 2:
            r["track"] = cstr_at(d, rel(sp))
    return r


def parse_sap(d):
    head = d[:4096]
    end = head.find(b"\xff\xff")
    lines = head[:end if end >= 0 else len(head)].decode("latin-1").split("\n")
    r = {"format": "SAP", "version": "", "playable": "yes"}
    kv = {}
    for ln in lines[1:80]:
        ln = ln.strip("\r ")
        m = re.match(r'^([A-Z]+)(?:\s+(.*))?$', ln)
        if m:
            kv.setdefault(m.group(1), (m.group(2) or "").strip().strip('"'))
    r["game"], r["author"] = clean(kv.get("NAME", "")), clean(kv.get("AUTHOR", ""))
    r["tracks"] = kv.get("SONGS", "1")
    r["chips"] = "POKEY x2" if "STEREO" in kv else "POKEY"
    r["note"] = ("type " + kv["TYPE"]) if "TYPE" in kv else ""
    if kv.get("DATE"): r["note"] += "; date " + clean(kv["DATE"])
    return r


def parse_gym(d):
    r = {"format": "GYM", "chips": "YM2612, SN76489", "playable": "yes"}
    if d[:4] == b"GYMX":
        r["track"], r["game"], r["author"] = fixed(d, 4, 32), fixed(d, 36, 32), fixed(d, 68, 32)    # author = publisher field
        r["note"] = "author column = publisher; emulator " + fixed(d, 100, 32)
    else:
        r["note"] = "headerless GYM (no tags)"
    return r


def parse_sid(d):
    r = {"format": "SID", "version": "%s v%d" % (d[:4].decode("ascii", "replace"), b16(d, 4)), "playable": "yes"}
    ver = b16(d, 4)
    r["tracks"] = str(b16(d, 0x0E))
    r["game"], r["author"] = fixed(d, 0x16, 32), fixed(d, 0x36, 32)
    rel = fixed(d, 0x56, 32)
    models, nsid, flags = [], 1, b16(d, 0x76) if ver >= 2 else 0
    m1 = flags >> 4 & 3
    models.append({1: "6581", 2: "8580", 3: "6581/8580"}.get(m1, "6581?"))
    if ver >= 3 and len(d) > 0x7C:
        for i, (adr, sh) in enumerate(((d[0x7A], 6), (d[0x7B], 8))):
            if adr and adr not in (0xFF,):
                nsid += 1
                models.append({1: "6581", 2: "8580", 3: "6581/8580"}.get(flags >> sh & 3, "same"))
    sidnames = []
    for m in models:
        for part in m.split("/"):
            t = "SID " + part
            if t not in sidnames and part != "same": sidnames.append(t)
    r["chips"] = ", ".join(sidnames) + (" x%d" % nsid if nsid > 1 else "")
    clock = {1: "PAL", 2: "NTSC", 3: "PAL/NTSC"}.get(flags >> 2 & 3, "")
    r["note"] = "released " + rel + ("; " + clock if clock else "") + ("; model unspecified (6581 assumed)" if not m1 else "")
    return r


def parse_ym(d):
    r = {"format": "YM", "chips": "YM2149", "playable": "yes", "system_raw": "Atari ST"}
    if d[2:7] in (b"-lh5-", b"-lh0-", b"-lh1-", b"-lh4-"):
        r["note"] = "LHA-packed container (%s): tags not read" % d[2:7].decode()
        r["game"] = ""
        return r
    r["version"] = d[:4].decode("latin-1", "replace")
    if d[:2] != b"YM":
        return r
    if d[:4] in (b"YMT1", b"YMT2", b"MIX1"):
        r["playable"] = "no: %s variant refused (pc_backend_ym.c)" % r["version"]
    if d[4:12] == b"LeOnArD!" and d[:4] in (b"YM5!", b"YM6!"):
        dd = b16(d, 20)
        p = 34
        for _ in range(dd):
            if p + 4 > len(d): return r
            p += 4 + b32(d, p)
        parts = d[p:p + 600].split(b"\0")
        r["game"], r["author"] = txt(parts[0]) if parts else "", txt(parts[1]) if len(parts) > 1 else ""
    return r


def parse_hvl(d, fmt):
    r = {"format": fmt, "chips": "AHX/HVL synth (Paula-style)", "playable": "yes", "version": str(d[3]) if len(d) > 3 else ""}
    r["game"] = cstr_at(d, b16(d, 4), 128)
    r["game_from"] = "tag(song name)"
    return r


def parse_s98(d):
    r = {"format": "S98", "playable": "no: format not supported", "version": d[3:4].decode("ascii", "replace")}
    names = {1: "YM2149", 2: "YM2203", 3: "YM2612", 4: "YM2608", 5: "YM2151", 6: "YM2413", 7: "YM3526", 8: "YM3812", 9: "YMF262", 15: "AY8910", 16: "SN76489"}
    chips = []
    if d[3:4] == b"3":
        for i in range(min(u32(d, 0x1C), 8)):
            t = u32(d, 0x20 + i * 16)
            if t: chips.append(names.get(t, "dev%d" % t))
    else:
        chips.append("YM2608 (v0/v1/v2 default)")
    r["chips"] = ", ".join(chips)
    tag = u32(d, 0x10)
    if 0 < tag < len(d):
        body = d[tag:tag + 8192]
        if body[:3] == b"\xef\xbb\xbf": body = body[3:]
        if body[:5] == b"[S98]":
            kv = {}
            for ln in body[5:].replace(b"\r", b"").split(b"\n")[:40]:
                if b"=" in ln:
                    k, v = ln.split(b"=", 1)
                    kv[k.strip().lower().decode("latin-1")] = txt(v)
            r["track"], r["game"] = kv.get("title", ""), kv.get("game", "")
            r["author"], r["system_raw"] = kv.get("artist", ""), kv.get("system", "")
    return r


PSF_VERS = {0x01: ("PSF", "PlayStation"), 0x02: ("PSF2", "PlayStation 2"), 0x11: ("SSF", "Sega Saturn"), 0x12: ("DSF", "Sega Dreamcast"),
            0x21: ("USF", "Nintendo 64"), 0x22: ("GSF", "Game Boy Advance"), 0x23: ("SNSF", "SNES"), 0x24: ("2SF", "Nintendo DS"),
            0x41: ("QSF", "Arcade (Capcom Q-Sound)"), 0x13: ("PSF-Genesis", "Sega Genesis / Mega Drive")}


def parse_psf(d):
    v = d[3] if len(d) > 3 else 0
    name, system = PSF_VERS.get(v, ("PSF?", ""))
    r = {"format": name, "system_raw": system, "chips": system + " CPU+SPU (emulated whole console)", "playable": "no: format not supported", "version": "%02x" % v}
    p = 16 + u32(d, 4) + u32(d, 8)
    if 0 < p < len(d):
        tag = d[p:p + 4096]
        if tag.startswith(b"[TAG]"):
            kv = {}
            for ln in tag[5:].replace(b"\r", b"").split(b"\n")[:60]:
                if b"=" in ln:
                    k, vv = ln.split(b"=", 1)
                    kv.setdefault(k.strip().lower().decode("latin-1"), txt(vv))
            r["track"], r["game"], r["author"] = kv.get("title", ""), kv.get("game", ""), kv.get("artist", "")
    return r


def parse_mod(d):
    return {"format": "MOD", "system_raw": "Tracker (Amiga MOD)", "chips": "PCM samples (libxmp)", "playable": "yes", "game": fixed(d, 0, 20), "game_from": "tag(module title)"}


def identify(name, d):
    """(rec) from the content, the extension only as a hint. None = not a chip music file."""
    ext = os.path.splitext(name.lower())[1]
    if name.lower().endswith(".vgm.gz"):
        ext = ".vgz"
    if d[:2] == b"\x1f\x8b" and ext in (".vgz", ".vgm"):
        try:
            d = zlib.decompressobj(31).decompress(d, MAXVGM)
        except zlib.error:
            return {"format": "VGZ", "playable": "no: gzip damaged", "note": "gunzip failed"}
        ext_fmt = "VGZ"
    else:
        ext_fmt = "VGM"
    if d[:4] == b"Vgm ":
        return parse_vgm(d, ext_fmt)
    if d[:5] == b"NESM\x1a": return parse_nsf(d)
    if d[:4] == b"NSFE": return parse_nsfe(d)
    if d[:11] == b"SNES-SPC700": return parse_spc(d)
    if d[:3] == b"GBS" and ext in (".gbs", ""): return parse_gbs(d)
    if d[:4] == b"HESM": return parse_hes(d)
    if d[:4] in (b"KSCC", b"KSSX"): return parse_kss(d)
    if d[:4] == b"ZXAY": return parse_ay(d)
    if d[:3] == b"SAP" and d[3:5] == b"\r\n": return parse_sap(d)
    if d[:4] in (b"PSID", b"RSID"): return parse_sid(d)
    if d[:3] == b"THX": return parse_hvl(d, "AHX")
    if d[:3] == b"HVL": return parse_hvl(d, "HVL")
    if d[:3] == b"S98": return parse_s98(d)
    if d[:3] == b"PSF" and ext in (".gsf", ".minigsf", ".psf", ".minipsf", ".psf2", ".usf", ".miniusf", ".2sf", ".mini2sf", ".ssf", ".dsf", ".qsf", ".snsf"):
        return parse_psf(d)
    if d[:4] == b"SGC\x1a": return {"format": "SGC", "playable": "no: format not supported (not in GME 0.6.5)", "chips": "SN76489 (+YM2413)", "game": fixed(d, 0x20, 32), "author": fixed(d, 0x40, 32)}
    if d[:4] == b"GYMX" or ext == ".gym": return parse_gym(d)
    if ext == ".ym" and (d[:2] == b"YM" or d[2:7].startswith(b"-lh")): return parse_ym(d)
    if d[:17] == b"Extended Module: ":
        return {"format": "XM", "system_raw": "Tracker (FastTracker 2)", "chips": "PCM samples (libxmp)", "playable": "yes", "game": fixed(d, 17, 20), "game_from": "tag(module title)"}
    if d[:4] == b"IMPM":
        return {"format": "IT", "system_raw": "Tracker (Impulse Tracker)", "chips": "PCM samples (libxmp)", "playable": "yes", "game": fixed(d, 4, 26), "game_from": "tag(module title)"}
    if d[0x2C:0x30] == b"SCRM":
        return {"format": "S3M", "system_raw": "Tracker (Scream Tracker 3)", "chips": "PCM samples (libxmp)", "playable": "yes", "game": fixed(d, 0, 28), "game_from": "tag(module title)"}
    if len(d) > 1084 and (d[1080:1084] in (b"M.K.", b"M!K!", b"FLT4", b"FLT8", b"4CHN", b"6CHN", b"8CHN", b"CD81", b"OKTA", b"OCTA", b"16CN", b"32CN") or re.match(rb"^\d{1,2}(CH|CN)", d[1080:1084])):
        return parse_mod(d)
    if ext == ".p8" and d[:16].lower().startswith(b"pico-8 cartridge"):
        return {"format": "P8", "chips": "PICO-8 synth", "playable": "yes", "system_raw": "PICO-8"}
    # content did not match: classify by extension only (unverified)
    if ext in TIERS:
        o, x = TIERS[ext]
        cells = [("AdPlug", o), ("libxmp", x)]
        tiers = ["%s %s" % (b, "stable" if c == 1 else "experimental") for b, c in cells if c]
        kind = "OPL" if o else "TRK"
        play = "yes" if any(c == 1 for _, c in cells) else "experimental (setting 實驗性格式 must be on)"
        return {"format": "%s:%s" % (kind, ext[1:].upper()), "playable": play, "chips": "OPL2/OPL3 (AdPlug)" if o else "PCM samples (libxmp)",
                "system_raw": "DOS / AdLib" if o else "Tracker", "note": "by extension only, content not verified; " + "/".join(tiers)}
    if ext in UNPLAYED_EXTS:
        return {"format": ext[1:].upper(), "playable": "no: format not supported", "note": "by extension only, content not verified"}
    return None


def finish(rec, name):
    """Fill system, game fallback, defaults."""
    fmt = rec.get("format", "")
    if not rec.get("game"):
        stem = os.path.splitext(os.path.basename(name))[0]
        rec["game"], rec["game_from"] = stem, "filename"
    elif not rec.get("game_from"):
        rec["game_from"] = "tag"
    rec["system"] = canon_system(rec.pop("system_raw", ""), fmt.split(":")[0], rec.get("chips", ""))
    return rec


# ---------------------------------------------------------------- walking
def wanted_ext(name):
    n = name.lower()
    if n.endswith(".p8.png"): return False
    ext = os.path.splitext(n)[1]
    return n.endswith(".vgm.gz") or ext in NATIVE_EXTS or ext in UNPLAYED_EXTS or ext in TIERS or ext in TRACKER_VERIFIED


def skip_dir(n):
    return n in SKIP_DIRS or n == "build" or n.startswith("build-") or n.startswith("build_")


def emit(rows, root, rel, size, d, name):
    try:
        rec = identify(name, d)
    except Exception as e:      # a parser must never take the run down
        rec = {"format": "ERR", "playable": "no: parser error", "note": clean(repr(e), 80)}
    if rec is None:
        return
    rec = finish(rec, name)
    rec.update(root=root, path=rel, size=str(size), sha1=hashlib.sha1(d + str(size).encode()).hexdigest()[:16], fixture="1" if FIXTURE_RE.search(rel) else "0")
    rows.append(rec)


def scan_zip(rows, root, rel, path):
    try:
        with zipfile.ZipFile(path) as z:
            infos = z.infolist()[:MAXZIP_MEMBERS]
            for zi in infos:
                if zi.is_dir() or zi.flag_bits & 1 or not wanted_ext(zi.filename):
                    continue
                cap = MAXVGM if zi.filename.lower().endswith((".vgm", ".vgz", ".gz")) else MAXREAD
                try:
                    with z.open(zi) as f:
                        d = f.read(cap)
                except (RuntimeError, zipfile.BadZipFile, NotImplementedError, OSError, zlib.error):
                    continue
                emit(rows, root, "%s!%s" % (rel, clean(zi.filename, 200)), zi.file_size, d, zi.filename)
    except (zipfile.BadZipFile, OSError, NotImplementedError):
        pass


def scan(dirs):
    rows = []
    for top in dirs:
        top = os.path.abspath(top)
        root = os.path.basename(top.rstrip("/")) or top
        for cur, subs, files in os.walk(top, followlinks=False):
            subs[:] = sorted(s for s in subs if not skip_dir(s))
            for fn in sorted(files):
                p = os.path.join(cur, fn)
                try:
                    st = os.lstat(p)
                except OSError:
                    continue
                if not stat.S_ISREG(st.st_mode):
                    continue
                rel = os.path.relpath(p, top)
                if fn.lower().endswith(".zip") and st.st_size < (256 << 20):
                    scan_zip(rows, root, rel, p)
                    continue
                if not wanted_ext(fn) or st.st_size == 0:
                    continue
                cap = MAXVGM if fn.lower().endswith((".vgm", ".vgz", ".gz")) else MAXREAD
                try:
                    with open(p, "rb") as f:
                        d = f.read(cap)
                except OSError:
                    continue
                emit(rows, root, rel, st.st_size, d, fn)
    return rows


def write_tsv(rows, out):
    out.write("\t".join(COLS) + "\n")
    for r in rows:
        out.write("\t".join(clean(r.get(c, ""), 400) for c in COLS) + "\n")


# ---------------------------------------------------------------- report: chips x files
# (container format, chip token, who renders it)
SUPPORTED_CELLS = [
    ("VGM/VGZ", "SN76489", "GME Sms_Apu"), ("VGM/VGZ", "YM2612", "GME Ym2612_GENS"), ("VGM/VGZ", "YM2413", "GME Ym2413_Emu (emu2413)"),
    ("VGM/VGZ", "YM3812", "AdPlug OPL route"), ("VGM/VGZ", "YMF262", "AdPlug OPL route (OPL2 core; 4-op refused)"),
    ("GYM", "YM2612", "GME"), ("GYM", "SN76489", "GME"),
    ("NSF/NSFE", "NES APU", "GME Nes_Apu"), ("NSF/NSFE", "VRC6", "GME"), ("NSF/NSFE", "VRC7", "GME + emu2413"), ("NSF/NSFE", "FDS", "GME"),
    ("NSF/NSFE", "MMC5", "GME"), ("NSF/NSFE", "N163", "GME Nes_Namco_Apu"), ("NSF/NSFE", "Sunsoft 5B", "GME Nes_Fme7_Apu"),
    ("SPC", "SPC700", "GME"), ("GBS", "GB APU", "GME"), ("HES", "HuC6280", "GME"),
    ("KSS", "AY8910", "GME Ay_Apu"), ("KSS", "MSX-MUSIC", "GME + emu2413 (patch 0009)"), ("KSS", "SN76489", "GME"),
    ("KSS", "MSX-AUDIO", "NOT emulated (silent)"),
    ("AY", "AY8910", "GME"), ("SAP", "POKEY", "GME Sap_Apu"), ("SAP", "POKEY x2", "GME"),
    ("SID", "SID 6581", "cRSID"), ("SID", "SID 8580", "cRSID"), ("SID", "SID x2+", "cRSID (up to 4)"),
    ("YM", "YM2149", "own YM2149 model"), ("AHX", "AHX/HVL", "libhvl"), ("HVL", "AHX/HVL", "libhvl"),
    ("P8", "PICO-8", "own synth"), ("OPL:*", "OPL2/OPL3", "AdPlug (stable/experimental per extension)"),
    ("MOD/XM/S3M/IT", "PCM samples", "libxmp"), ("TRK:*", "PCM samples", "libxmp"),
]


def row_in_container(r, cont):
    f = r["format"]
    if cont == "VGM/VGZ": return f in ("VGM", "VGZ")
    if cont == "NSF/NSFE": return f in ("NSF", "NSFE")
    if cont == "MOD/XM/S3M/IT": return f in ("MOD", "XM", "S3M", "IT")
    if cont.endswith(":*"): return f.startswith(cont[:-1])
    return f == cont


def row_has_chip(r, chip):
    toks = [t.strip() for t in r["chips"].split(",")]
    base = {re.sub(r" x\d+$", "", t) for t in toks}
    if chip == "SID x2+": return any(re.search(r"SID .* x[234]$", t) for t in toks)
    if chip == "POKEY x2": return "POKEY x2" in toks
    if chip == "SPC700": return any(t.startswith("SPC700") for t in toks)
    if chip == "GB APU": return any(t.startswith("GB APU") for t in toks)
    if chip == "MSX-MUSIC": return any(t.startswith("MSX-MUSIC") for t in toks)
    if chip == "MSX-AUDIO": return any(t.startswith("MSX-AUDIO") for t in toks)
    if chip == "AHX/HVL": return any(t.startswith("AHX/HVL") for t in toks)
    if chip == "OPL2/OPL3": return any(t.startswith("OPL") for t in toks)
    if chip == "PCM samples": return any(t.startswith("PCM") for t in toks)
    return chip in base or chip in toks


def cell(rows):
    """(games, files, fixture files, example games) over distinct files; games and files count the non-fixture rows (all rows when there are no others)."""
    rows = list({r["sha1"]: r for r in rows}.values())       # identical files count once
    real = [r for r in rows if r["fixture"] != "1"]
    fx = len(rows) - len(real)
    games = collections.OrderedDict()
    for r in real:
        k = r["game"].strip().lower()
        if r["game_from"] == "filename":       # no tag: a file name stands for itself, one game per name
            k = "f:" + k
        games.setdefault(k, r["game"])
    ex = [g for k, g in games.items() if not k.startswith("f:")][:3] or list(games.values())[:3]
    return len(games), len(real), fx, ex


def md(s): return s.replace("|", "/")


def report(tsv):
    with open(tsv, "r", encoding="utf-8") as f:
        lines = f.read(256 << 20).split("\n")
    head = lines[0].split("\t")
    rows = [dict(zip(head, ln.split("\t"))) for ln in lines[1:] if ln]
    for r in rows:
        for c in COLS: r.setdefault(c, "")
    out = []
    out.append("| Container | Chip | Rendered by | Games | Files | Fixture files (not counted) | Examples |")
    out.append("|---|---|---|---:|---:|---:|---|")
    empty, thin = [], []
    for cont, chip, who in SUPPORTED_CELLS:
        sel = [r for r in rows if row_in_container(r, cont) and (cont.endswith(":*") or row_has_chip(r, chip))]
        g, n, fx, ex = cell(sel) if sel else (0, 0, 0, [])
        out.append("| %s | %s | %s | %d | %d | %d | %s |" % (cont, chip, md(who), g, n, fx, md("; ".join(ex))))
        if "NOT emulated" in who: continue
        if n == 0: empty.append("%s / %s%s" % (cont, chip, " (only %d fixture files)" % fx if fx else ""))
        elif g < 3: thin.append("%s / %s (%d games, %d files)" % (cont, chip, g, n))
    out.append("")
    out.append("EMPTY: " + (", ".join(empty) or "none"))
    out.append("")
    out.append("THIN (under 3 games): " + ("; ".join(thin) or "none"))
    out.append("")
    out.append("By system (all formats):")
    out.append("")
    out.append("| System | Games | Files | Fixture files (not counted) | Formats | Examples |")
    out.append("|---|---:|---:|---:|---|---|")
    bysys = collections.defaultdict(list)
    for r in rows: bysys[r["system"]].append(r)
    for s, rs in sorted(bysys.items(), key=lambda kv: -len(kv[1])):
        g, n, fx, ex = cell(rs)
        fm = collections.Counter(r["format"] for r in rs)
        out.append("| %s | %d | %d | %d | %s | %s |" % (md(s), g, n, fx, md(", ".join("%s %d" % kv for kv in fm.most_common(6))), md("; ".join(ex))))
    out.append("")
    out.append("Not playable by the firmware (distinct files):")
    out.append("")
    out.append("| Verdict | Format | Files | Examples |")
    out.append("|---|---|---:|---|")
    bad = collections.defaultdict(list)
    for r in rows:
        if not r["playable"].startswith(("yes",)): bad[(r["playable"], r["format"])].append(r)
    for (pl, fm), rs in sorted(bad.items(), key=lambda kv: -len(kv[1])):
        uniq = list({r["sha1"]: r for r in rs}.values())       # all rows here, fixtures included
        out.append("| %s | %s | %d | %s |" % (md(pl), fm, len(uniq), md("; ".join(sorted({r["game"] for r in uniq})[:3]))))
    out.append("")
    out.append("Total rows: %d, distinct files: %d" % (len(rows), len({r["sha1"] for r in rows})))
    print("\n".join(out))


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("dirs", nargs="*")
    ap.add_argument("--out")
    ap.add_argument("--report", metavar="TSV")
    a = ap.parse_args()
    if a.report:
        report(a.report)
        return 0
    if not a.dirs:
        ap.error("give at least one directory")
    rows = scan(a.dirs)
    if a.out:
        os.makedirs(os.path.dirname(os.path.abspath(a.out)), exist_ok=True)
        with open(a.out, "w", encoding="utf-8") as f:
            write_tsv(rows, f)
    else:
        write_tsv(rows, sys.stdout)
    print("%d files" % len(rows), file=sys.stderr)
    return 0


if __name__ == "__main__":
    sys.exit(main())
