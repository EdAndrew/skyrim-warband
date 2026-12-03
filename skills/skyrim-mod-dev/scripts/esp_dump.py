#!/usr/bin/env python3
"""Dump or compare Skyrim plugins (.esp/.esm/.esl).

Usage:
    python esp_dump.py Plugin.esp                    # one line per record: type, formID, EditorID, name, conditions
    python esp_dump.py Plugin.esp --raw --type INFO  # every subrecord as hex
    python esp_dump.py Plugin.esp --strings <dir>    # resolve localized strings from <dir>/<Plugin>_<lang>.*
    python esp_dump.py A.esp --compare B.esp         # masters, record set and per-field differences
Options: --type FACT,QUST  --lang english
"""
import argparse, os, struct, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from skyrim_common import Plugin, read_strings, subrecords

FUNCS = {71: "GetInFaction", 73: "GetFactionRank", 74: "GetGlobalValue", 77: "GetRandomPercent", 453: "GetPlayerTeammate", 560: "HasKeyword"}  # verified; others print as fn<index>
OPS = ["==", "!=", ">", ">=", "<", "<="]
TEXT = {b"FULL", b"DESC", b"NAM1", b"RNAM", b"SHRT", b"CNAM", b"NNAM", b"ITXT"}


def ctda(v):
    op = OPS[v[0] >> 5] if (v[0] >> 5) < 6 else "?"
    val, fn = struct.unpack_from("<fH", v, 4)
    if v[0] & 0x04:   # "use global": the value field is a GLOB form ID
        val = f"global {struct.unpack_from('<I', v, 4)[0]:08X}"
    p1 = struct.unpack_from("<I", v, 12)[0]
    run = struct.unpack_from("<I", v, 20)[0]
    shown = val if isinstance(val, str) else f"{val:g}"
    return f"{FUNCS.get(fn, f'fn{fn}')}({p1:08X}) {op} {shown}" + ("" if run == 0 else f" runOn={run}") + (" OR" if v[0] & 0x01 else "")


def load_strings(plugin, folder, lang):
    if not folder:
        return {}
    base = os.path.splitext(plugin.name)[0]
    out = {}
    for kind in ("STRINGS", "DLSTRINGS", "ILSTRINGS"):
        f = os.path.join(folder, f"{base}_{lang}.{kind}")
        if os.path.exists(f):
            out.update(read_strings(f))
    return out


def text_of(plugin, tag, v, strings):
    if plugin.localized and len(v) == 4 and tag in TEXT:
        sid = struct.unpack("<I", v)[0]
        s = strings.get(sid)
        return f"<lstring {sid}>" if s is None else s.decode("utf-8", "replace")
    return v.split(b"\0")[0].decode("utf-8", "replace")


def dump(plugin, types, raw, strings):
    print(f"# {plugin.name} flags={plugin.flags:#x} localized={plugin.localized} light={plugin.light} masters={plugin.masters}")
    groups = {t.encode() for t in types} if types else None
    if groups and b"INFO" in groups:
        groups.add(b"DIAL")  # INFOs live in topic child groups under DIAL
    for typ, rid, rf, body in plugin.records(groups):
        if types and typ.decode() not in types:
            continue
        subs = subrecords(body)
        edid = next((v.split(b"\0")[0].decode("latin1") for t, v in subs if t == b"EDID"), "")
        if raw:
            print(f"{typ.decode()} {rid:08X} flags={rf:#x} {edid}")
            for t, v in subs:
                show = text_of(plugin, t, v, strings) if t in TEXT or t == b"EDID" else (v.hex() if len(v) <= 40 else v[:40].hex() + "...")
                print(f"    {t.decode('latin1')} [{len(v)}] {show}")
            continue
        name = next((text_of(plugin, t, v, strings) for t, v in subs if t in (b"FULL", b"NAM1")), "")
        conds = [ctda(v) for t, v in subs if t == b"CTDA" and len(v) >= 24]
        pnam = next((struct.unpack("<I", v)[0] for t, v in subs if t == b"PNAM" and typ == b"INFO" and len(v) == 4), None)
        line = f"{typ.decode()} {rid:08X} {edid} {name[:60]!r}" if name else f"{typ.decode()} {rid:08X} {edid}"
        if pnam is not None:
            line += f" prev={pnam:08X}"
        if conds:
            line += " IF " + " AND ".join(conds)
        print(line)


def compare(a, b):
    print("masters equal:", a.masters == b.masters)
    ra = {(t, r): s for t, r, _, s in a.records()}
    rb = {(t, r): s for t, r, _, s in b.records()}
    print(f"records: {len(ra)} vs {len(rb)}; only in A: {len(set(ra) - set(rb))}; only in B: {len(set(rb) - set(ra))}")
    diffs = 0
    for k in sorted(set(ra) & set(rb)):
        sa, sb = subrecords(ra[k]), subrecords(rb[k])
        if sa == sb:
            continue
        da = {}
        for t, v in sa:
            da.setdefault(t, []).append(v)
        db = {}
        for t, v in sb:
            db.setdefault(t, []).append(v)
        fields = sorted({t for t in set(da) | set(db) if da.get(t) != db.get(t)})
        diffs += 1
        if diffs <= 40:
            print(f"  {k[0].decode()} {k[1]:08X}: {', '.join(f.decode('latin1') for f in fields)}")
    print("records with differences:", diffs)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("plugin")
    ap.add_argument("--type")
    ap.add_argument("--raw", action="store_true")
    ap.add_argument("--strings", help="folder containing Strings files")
    ap.add_argument("--lang", default="english")
    ap.add_argument("--compare")
    a = ap.parse_args()
    p = Plugin(a.plugin)
    if a.compare:
        compare(p, Plugin(a.compare))
        return
    folder = a.strings or os.path.join(os.path.dirname(os.path.abspath(a.plugin)), "Strings")
    dump(p, a.type.split(",") if a.type else None, a.raw, load_strings(p, folder, a.lang))


if __name__ == "__main__":
    main()