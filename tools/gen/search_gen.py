#!/usr/bin/env python3
# SPDX-License-Identifier: LGPL-2.1-or-later
"""Writes components/player_core/src/pc_search_tbl.c: the reading table of the song search (pc_search.c).
Source: Unihan_Readings.txt (Unicode Character Database, Unicode License v3; see THIRD_PARTY_NOTICES.md), fields kMandarin, kHanyuPinyin,
kXHC1983, kHanyuPinlu. Every reading of a character is kept (polyphones), tones dropped, ü written v. Zhuyin is derived from the pinyin here.

  search_gen.py --unihan DIR     write the table (DIR holds Unihan_Readings.txt; download Unihan.zip from unicode.org/Public/UCD/latest/ucd/)
  search_gen.py --selftest       check the pinyin -> zhuyin conversion
Table: syllables (pinyin text, zhuyin symbols) + for U+4E00..U+9FFF an offset into a list of syllable ids (high bit = last id of the character)."""
import re, sys, os, unicodedata

ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
OUT = os.path.join(ROOT, "components", "player_core", "src", "pc_search_tbl.c")
LO, HI = 0x4E00, 0x9FFF

ZY = "ㄅㄆㄇㄈㄉㄊㄋㄌㄍㄎㄏㄐㄑㄒㄓㄔㄕㄖㄗㄘㄙㄧㄨㄩㄚㄛㄜㄝㄞㄟㄠㄡㄢㄣㄤㄥㄦ"      # symbol id = index
INIT = {"b": "ㄅ", "p": "ㄆ", "m": "ㄇ", "f": "ㄈ", "d": "ㄉ", "t": "ㄊ", "n": "ㄋ", "l": "ㄌ", "g": "ㄍ", "k": "ㄎ", "h": "ㄏ",
        "j": "ㄐ", "q": "ㄑ", "x": "ㄒ", "zh": "ㄓ", "ch": "ㄔ", "sh": "ㄕ", "r": "ㄖ", "z": "ㄗ", "c": "ㄘ", "s": "ㄙ"}
FINAL = {"a": "ㄚ", "o": "ㄛ", "e": "ㄜ", "ai": "ㄞ", "ei": "ㄟ", "ao": "ㄠ", "ou": "ㄡ", "an": "ㄢ", "en": "ㄣ", "ang": "ㄤ", "eng": "ㄥ", "er": "ㄦ",
         "i": "ㄧ", "ia": "ㄧㄚ", "io": "ㄧㄛ", "ie": "ㄧㄝ", "iao": "ㄧㄠ", "iu": "ㄧㄡ", "ian": "ㄧㄢ", "in": "ㄧㄣ", "iang": "ㄧㄤ", "ing": "ㄧㄥ",
         "iong": "ㄩㄥ", "u": "ㄨ", "ua": "ㄨㄚ", "uo": "ㄨㄛ", "uai": "ㄨㄞ", "ui": "ㄨㄟ", "uan": "ㄨㄢ", "un": "ㄨㄣ", "uang": "ㄨㄤ", "ong": "ㄨㄥ",
         "v": "ㄩ", "ve": "ㄩㄝ", "van": "ㄩㄢ", "vn": "ㄩㄣ", "ue": "ㄩㄝ", "e^": "ㄝ"}
ZERO = {"yi": "ㄧ", "ya": "ㄧㄚ", "yo": "ㄧㄛ", "ye": "ㄧㄝ", "yao": "ㄧㄠ", "you": "ㄧㄡ", "yan": "ㄧㄢ", "yin": "ㄧㄣ", "yang": "ㄧㄤ", "ying": "ㄧㄥ",
        "yong": "ㄩㄥ", "wu": "ㄨ", "wa": "ㄨㄚ", "wo": "ㄨㄛ", "wai": "ㄨㄞ", "wei": "ㄨㄟ", "wan": "ㄨㄢ", "wen": "ㄨㄣ", "wang": "ㄨㄤ", "weng": "ㄨㄥ",
        "yu": "ㄩ", "yue": "ㄩㄝ", "yuan": "ㄩㄢ", "yun": "ㄩㄣ", "e": "ㄜ", "ê": "ㄝ", "er": "ㄦ", "a": "ㄚ", "o": "ㄛ", "ai": "ㄞ", "ei": "ㄟ",
        "ao": "ㄠ", "ou": "ㄡ", "an": "ㄢ", "en": "ㄣ", "ang": "ㄤ", "eng": "ㄥ"}
SYLLABLE = re.compile(r"^[a-zv]+$")


def strip_tone(s):
    s = unicodedata.normalize("NFD", s.lower())
    s = s.replace("u\u0308", "v")              # ü with or without a tone mark
    s = "".join(c for c in s if not unicodedata.combining(c))
    return s


def zhuyin(py):
    """Toneless pinyin (ü as v) -> bopomofo symbols, or None when the syllable has no standard spelling (m, n, ng, hm ...)."""
    if py in ZERO:
        return ZERO[py]
    for ini in ("zh", "ch", "sh") + tuple("bpmfdtnlgkhjqxrzcs"):
        if py.startswith(ini) and ini in INIT:
            fin = py[len(ini):]
            if fin == "":
                return INIT[ini] if ini in ("zh", "ch", "sh", "r", "z", "c", "s") else None    # zhi chi shi ri zi ci si
            if fin in ("i",) and ini in ("zh", "ch", "sh", "r", "z", "c", "s"):
                return INIT[ini]
            if ini in "jqx" and fin.startswith("u"):                                  # ju qu xu: the u is ü
                fin = "v" + fin[1:]
            if ini in ("b", "p", "m", "f") and fin == "o":
                return INIT[ini] + "ㄛ"
            if fin in FINAL:
                return INIT[ini] + FINAL[fin]
            return None
    return None


def selftest():
    cases = {"zhong": "ㄓㄨㄥ", "guo": "ㄍㄨㄛ", "lian": "ㄌㄧㄢ", "qu": "ㄑㄩ", "yi": "ㄧ", "wu": "ㄨ", "yu": "ㄩ", "bo": "ㄅㄛ", "zhi": "ㄓ", "ci": "ㄘ",
             "ri": "ㄖ", "nv": "ㄋㄩ", "lve": "ㄌㄩㄝ", "xue": "ㄒㄩㄝ", "juan": "ㄐㄩㄢ", "jun": "ㄐㄩㄣ", "yong": "ㄩㄥ", "weng": "ㄨㄥ", "yue": "ㄩㄝ",
             "hui": "ㄏㄨㄟ", "liu": "ㄌㄧㄡ", "lun": "ㄌㄨㄣ", "er": "ㄦ", "ai": "ㄞ", "e": "ㄜ", "me": "ㄇㄜ", "xiong": "ㄒㄩㄥ", "shuang": "ㄕㄨㄤ",
             "ying": "ㄧㄥ", "you": "ㄧㄡ", "wei": "ㄨㄟ", "fo": "ㄈㄛ", "lo": "ㄌㄛ", "ng": None, "m": None}
    bad = [(k, zhuyin(k), v) for k, v in cases.items() if zhuyin(k) != v]
    for b in bad:
        print("FAIL", b)
    assert not bad
    assert strip_tone("nǚ") == "nv" and strip_tone("zhōng") == "zhong"
    print("search_gen selftest ok")


def read_unihan(d):
    rd = {}
    pat = re.compile(r"^U\+([0-9A-F]+)\t(kMandarin|kHanyuPinyin|kXHC1983|kHanyuPinlu)\t(.*)$")
    with open(os.path.join(d, "Unihan_Readings.txt"), encoding="utf-8") as f:
        for line in f:
            m = pat.match(line.rstrip("\n"))
            if not m:
                continue
            cp = int(m.group(1), 16)
            if not LO <= cp <= HI:
                continue
            field, val = m.group(2), m.group(3)
            if field == "kMandarin":
                toks = val.split()
            elif field == "kHanyuPinyin":
                toks = [t for part in val.split() for t in part.split(":", 1)[-1].split(",")]
            elif field == "kXHC1983":
                toks = [part.split(":", 1)[-1] for part in val.split()]
            else:
                toks = [re.sub(r"\(.*", "", t) for t in val.split()]
            lst = rd.setdefault(cp, [])
            for t in toks:
                s = strip_tone(t)
                if SYLLABLE.match(s) and s not in lst:
                    lst.append(s)
    return rd


def main():
    if "--selftest" in sys.argv:
        selftest(); return
    if "--unihan" not in sys.argv:
        print(__doc__); sys.exit(2)
    selftest()
    rd = read_unihan(sys.argv[sys.argv.index("--unihan") + 1])
    syl = sorted({s for l in rd.values() for s in l if zhuyin(s) is not None})
    ids = {s: i for i, s in enumerate(syl)}
    assert len(syl) < 0x8000
    offs, data = [], [0xFFFF]              # data[0] = padding, so offset 0 means "no reading"
    for cp in range(LO, HI + 1):
        l = [ids[s] for s in rd.get(cp, []) if s in ids]
        if not l:
            offs.append(0); continue
        offs.append(len(data))
        data.extend(l[:-1]); data.append(l[-1] | 0x8000)
    assert len(data) < 0x10000, len(data)
    o = ["// SPDX-License-Identifier: LGPL-2.1-or-later",
         "// GENERATED by tools/gen/search_gen.py from the Unicode Unihan readings (Unicode License v3). Do not edit.",
         '#include "pc/pc_search_tbl.h"',
         "const uint16_t pc_srch_nsyl = %d;" % len(syl),
         "const pc_srch_syl_t pc_srch_syl[%d] = {" % len(syl)]
    for s in syl:
        z = zhuyin(s)
        o.append('    {"%s", {%s}, %d},' % (s, ",".join(str(ZY.index(c)) for c in z), len(z)))
    o.append("};")
    o.append("const uint16_t pc_srch_off[%d] = {" % len(offs))
    for i in range(0, len(offs), 16):
        o.append("    " + ",".join(str(v) for v in offs[i:i + 16]) + ",")
    o.append("};")
    o.append("const uint16_t pc_srch_ids[%d] = {" % len(data))
    for i in range(0, len(data), 16):
        o.append("    " + ",".join(str(v) for v in data[i:i + 16]) + ",")
    o.append("};")
    with open(OUT, "w", encoding="utf-8") as f:
        f.write("\n".join(o) + "\n")
    print("wrote", OUT, "syllables", len(syl), "chars", sum(1 for v in offs if v), "ids", len(data))


main()
