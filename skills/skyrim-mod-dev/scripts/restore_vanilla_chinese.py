#!/usr/bin/env python3
"""Restore Chinese base-game text in non-localized plugins that override vanilla records.

The Chinese game translation only ships STRINGS for Skyrim.esm / Update / DLC / CC. Non-localized plugins
(Lux, Pandorable's NPCs, Bijin, USSEP without its translation, ...) carry English text inline and win by load
order. This script copies the Chinese text of the overridden base-game record into fields that are still
English and writes patched copies of those plugins into an MO2 mod. Already-Chinese fields and records new
to a mod are left untouched; original mod files are never modified.

    python restore_vanilla_chinese.py --mo2 E:/games/mo2 --game-data "E:/steam/steamapps/common/Skyrim Special Edition/Data" \
        [--profile Default] [--out-mod "Chinese Text Restore (auto)"] [--exclude "unofficial skyrim special edition patch.esp"] [--lang chinese]

Afterwards: enable the output mod in MO2 and give it the highest priority (bottom of the left list).
Rerun after updating any patched mod, the base translation, or the load order. Close MO2 and the game first.
"""
import argparse, struct, zlib, os, re, json, collections

ap = argparse.ArgumentParser()
ap.add_argument("--mo2", required=True)
ap.add_argument("--profile", default="Default")
ap.add_argument("--game-data", required=True)
ap.add_argument("--out-mod", default="Chinese Text Restore (auto)")
ap.add_argument("--exclude", action="append", default=[], help="plugin handled by a dedicated translation (repeatable)")
ap.add_argument("--lang", default="chinese")
ap.add_argument("--skip", action="append", default=["skyrimwarband.esp"], help="own plugins to leave alone")
args = ap.parse_args()
MODS = os.path.join(args.mo2, "mods"); GAME = args.game_data; PROF = os.path.join(args.mo2, "profiles", args.profile)
OUT_MOD = args.out_mod
EXCLUDE = {x.lower() for x in args.exclude}
enabled_mods = [l[1:].strip() for l in open(PROF + "/modlist.txt", encoding="utf-8") if l.startswith("+")]
enabled_mods = [m for m in enabled_mods if m != OUT_MOD]
enabled = {l.strip()[1:].lower() for l in open(PROF + "/plugins.txt", encoding="utf-8") if l.startswith("*")}
BASE = ["Skyrim.esm","Update.esm","Dawnguard.esm","HearthFires.esm","Dragonborn.esm"]
order = [l.strip() for l in open(PROF + "/loadorder.txt", encoding="utf-8") if l.strip() and not l.startswith("#")]
order = [p for p in order if p in BASE or p.lower() in enabled or p.lower().startswith("cc")]
def locate(rel):
    for m in enabled_mods:
        f = os.path.join(MODS, m, rel)
        if os.path.exists(f): return f, m
    f = os.path.join(GAME, rel)
    return (f, "<Data>") if os.path.exists(f) else (None, None)
LTAGS = {b'FULL', b'DESC', b'SHRT', b'NAM1', b'RNAM', b'CNAM', b'NNAM', b'ITXT', b'DNAM', b'TNAM'}
def ltag_ok(typ, tag):
    if tag in (b'FULL', b'DESC'): return True
    return (typ, tag) in {(b'NPC_', b'SHRT'), (b'INFO', b'NAM1'), (b'INFO', b'RNAM'), (b'QUST', b'CNAM'), (b'QUST', b'NNAM'), (b'MESG', b'ITXT'),
                          (b'MGEF', b'DNAM'), (b'ACTI', b'RNAM'), (b'FLOR', b'RNAM'), (b'BOOK', b'CNAM'), (b'WOOP', b'TNAM'), (b'REGN', b'RDMP')}
def subrecs(b):
    out = []; i = 0; big = None
    while i + 6 <= len(b):
        t = b[i:i+4]; s = struct.unpack_from('<H', b, i+4)[0]
        if t == b'XXXX': big = struct.unpack_from('<I', b, i+6)[0]; i += 10; continue
        if big is not None: s = big; big = None
        out.append((t, b[i+6:i+6+s])); i += 6 + s
    return out
def pack(subs):
    o = b''
    for t, v in subs:
        if len(v) > 0xFFFF: o += b'XXXX' + struct.pack('<HI', 4, len(v)) + t + struct.pack('<H', 0) + v
        else: o += t + struct.pack('<H', len(v)) + v
    return o
def records(d, cb):
    hsz = struct.unpack_from('<I', d, 4)[0]
    def walk(s, e):
        j = s
        while j < e:
            if d[j:j+4] == b'GRUP':
                g = struct.unpack_from('<I', d, j+4)[0]; walk(j+24, j+g); j += g; continue
            sz, rf, rid = struct.unpack_from('<III', d, j+4); cb(d[j:j+4], rid, rf, j, sz); j += 24 + sz
    walk(24 + hsz, len(d))
def header(d):
    fl = struct.unpack_from('<I', d, 8)[0]; hsz = struct.unpack_from('<I', d, 4)[0]
    masters = [v.split(b'\0')[0].decode('latin1') for t, v in subrecs(d[24:24+hsz]) if t == b'MAST']
    return fl, masters
def load_strings(plugin):
    name = os.path.splitext(plugin)[0]; tbl = {}
    for kind in ("STRINGS", "DLSTRINGS", "ILSTRINGS"):
        f, _ = locate(f"Strings/{name}_{args.lang}.{kind}")
        if not f: continue
        b = open(f, 'rb').read(); n, sz = struct.unpack_from('<II', b, 0); base_ = 8 + n*8
        for i in range(n):
            sid, off = struct.unpack_from('<II', b, 8+i*8); q = base_ + off
            if kind == "STRINGS": tbl[sid] = b[q:b.find(b'\0', q)]
            else: ln = struct.unpack_from('<I', b, q)[0]; tbl[sid] = b[q+4:q+4+ln].rstrip(b'\0')
    return tbl
cjk = re.compile('[\u4e00-\u9fff]')
# ---------------------------------------------------------------- 1. Chinese text DB from localized masters (base + CC)
zh = {}   # (owner, localid, typ, tag) -> [bytes...]
loc_plugins = []
for p in order:
    f, _ = locate(p)
    if not f: continue
    d = open(f, 'rb').read(); fl, masters = header(d)
    if not (fl & 0x80): continue
    if not (p in BASE or p.lower().startswith("cc")): continue
    loc_plugins.append(p); tbl = load_strings(p)
    if not tbl: continue
    def cb(typ, rid, rf, j, sz):
        body = d[j+24:j+24+sz]
        if rf & 0x40000:
            try: body = zlib.decompress(body[4:])
            except Exception: return
        per = collections.defaultdict(list)
        for t, v in subrecs(body):
            if t in LTAGS and ltag_ok(typ, t) and len(v) == 4: per[t].append(tbl.get(struct.unpack('<I', v)[0]))
        if not per: return
        idx = rid >> 24; owner = (masters[idx] if idx < len(masters) else p).lower()
        for t, vals in per.items(): zh[(owner, rid & 0xFFFFFF, typ, t)] = vals
    records(d, cb)
print("chinese entries:", len(zh), "from", loc_plugins[:6], "...")
# ---------------------------------------------------------------- 2. patch non-localized plugins
os.makedirs(os.path.join(MODS, OUT_MOD), exist_ok=True)
report = []
for p in order:
    if p in BASE or p.lower().startswith("cc") or p.lower() in args.skip or p.lower() in EXCLUDE: continue
    f, mod = locate(p)
    if not f: continue
    d = open(f, 'rb').read(); fl, masters = header(d)
    if fl & 0x80: continue
    stat = collections.Counter()
    hsz = struct.unpack_from('<I', d, 4)[0]
    def rebuild(s, e):
        out = []; j = s
        while j < e:
            if d[j:j+4] == b'GRUP':
                g = struct.unpack_from('<I', d, j+4)[0]; inner = rebuild(j + 24, j + g)
                out.append(b'GRUP' + struct.pack('<I', 24 + len(inner)) + d[j+8:j+24] + inner); j += g; continue
            typ = d[j:j+4]; sz, rf, rid = struct.unpack_from('<III', d, j+4); hdr = bytearray(d[j:j+24]); raw = d[j+24:j+24+sz]
            idx = rid >> 24; owner = (masters[idx] if idx < len(masters) else p).lower()
            if idx < len(masters) and any((owner, rid & 0xFFFFFF, typ, t) in zh for t in (b'FULL', b'DESC', b'NAM1', b'RNAM', b'SHRT', b'CNAM', b'NNAM', b'ITXT', b'DNAM')):
                comp = bool(rf & 0x40000)
                try: body = zlib.decompress(raw[4:]) if comp else raw
                except Exception: body = None
                if body is not None:
                    subs = subrecs(body); seen = collections.Counter(); changed = False; new = []
                    counts = collections.Counter(t for t, _ in subs)
                    for t, v in subs:
                        k = (owner, rid & 0xFFFFFF, typ, t); n = seen[t]; seen[t] += 1
                        if k in zh and len(zh[k]) == counts[t] and v.endswith(b'\0') and len(v) > 1:
                            cur = v[:-1].decode('utf-8', 'replace'); cand = zh[k][n]
                            if cand and not cjk.search(cur) and re.search('[A-Za-z]', cur) and cjk.search(cand.decode('utf-8', 'replace')):
                                v = cand + b'\0'; changed = True; stat[typ.decode() + "." + t.decode()] += 1
                        new.append((t, v))
                    if changed:
                        nb = pack(new)
                        raw = (struct.pack('<I', len(nb)) + zlib.compress(nb)) if comp else nb
                        struct.pack_into('<I', hdr, 4, len(raw))
            out.append(bytes(hdr) + raw); j += 24 + sz
        return b''.join(out)
    body = rebuild(24 + hsz, len(d))
    total = sum(stat.values())
    if total == 0: continue
    dst = os.path.join(MODS, OUT_MOD, p)
    open(dst, 'wb').write(d[:24 + hsz] + body)
    report.append((p, mod, total, dict(stat.most_common(6))))
report.sort(key=lambda x: -x[2])
for p, mod, n, st in report: print(f"{n:6d}  {p:<48} [{mod[:34]}] {st}")
json.dump([r[:3] for r in report], open(os.path.join(MODS, OUT_MOD, "_restore_report.json"), "w", encoding="utf-8"), ensure_ascii=False, indent=1)
open(os.path.join(MODS, OUT_MOD, "meta.ini"), "w", encoding="utf-8").write("[General]\nmodid=0\nversion=1.0\nnotes=Generated by restore_vanilla_chinese.py: base-game Chinese text restored into non-localized override plugins.\n")
print("plugins patched:", len(report), "total texts:", sum(r[2] for r in report))