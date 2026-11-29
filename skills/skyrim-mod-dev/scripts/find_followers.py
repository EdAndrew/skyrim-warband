#!/usr/bin/env python3
"""Inventory follower candidates in an MO2 profile.

Lists NPCs defined by active plugins (not overrides) that are flagged unique and female, plus whether they are in
PotentialFollowerFaction / CurrentFollowerFaction (Skyrim.esm 0x05C84D / 0x05C84E). Followers that use their own
framework (e.g. Sofia, Ashe) do not have those factions, so check the "unique female" list as well.

    python find_followers.py --mo2 E:/games/mo2 --game-data "E:/steam/steamapps/common/Skyrim Special Edition/Data" [--all]
"""
import argparse, os, struct, sys
from collections import Counter
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from skyrim_common import MO2, Plugin, subrecords

POT, CUR = 0x05C84D, 0x05C84E


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--mo2", required=True)
    ap.add_argument("--profile", default="Default")
    ap.add_argument("--game-data")
    ap.add_argument("--all", action="store_true", help="include males and plugins defining many NPCs")
    a = ap.parse_args()
    mo2 = MO2(a.mo2, a.profile, a.game_data)
    rows = []
    for name in mo2.active_plugins():
        if name.lower() in ("skyrim.esm", "update.esm", "dawnguard.esm", "hearthfires.esm", "dragonborn.esm") or name.lower().startswith("cc"):
            continue
        path, mod = mo2.locate(name)
        if not path:
            continue
        p = Plugin(path)
        sky = [i for i, m in enumerate(p.masters) if m.lower() == "skyrim.esm"]
        for typ, rid, rf, body in p.records({b"NPC_"}):
            if rid >> 24 != len(p.masters):
                continue
            subs = subrecords(body)
            edid = full = ""
            flags = 0
            facs = set()
            for t, v in subs:
                if t == b"EDID":
                    edid = v.split(b"\0")[0].decode("latin1")
                elif t == b"FULL":
                    full = v.split(b"\0")[0].decode("utf-8", "replace") if not p.localized else f"<lstring {struct.unpack('<I', v)[0]}>"
                elif t == b"ACBS":
                    flags = struct.unpack_from("<I", v, 0)[0]
                elif t == b"SNAM" and sky:
                    fid = struct.unpack_from("<I", v, 0)[0]
                    if fid >> 24 == sky[0]:
                        facs.add(fid & 0xFFFFFF)
            female, unique = bool(flags & 1), bool(flags & 0x20)
            follower = POT in facs or CUR in facs
            if follower or a.all or (female and unique and full):
                rows.append((name, mod, rid & 0xFFFFFF, edid, full, female, follower))
    per = Counter(r[0] for r in rows)
    for name, mod, lid, edid, full, female, follower in rows:
        if not a.all and not follower and per[name] > 6:
            continue
        print(f"{'*' if follower else ' '} {name:<42} {lid:06X} {'F' if female else 'M'} {edid:<32} {full[:24]:<24} [{mod}]")
    print("* = in PotentialFollowerFaction/CurrentFollowerFaction")


if __name__ == "__main__":
    main()
