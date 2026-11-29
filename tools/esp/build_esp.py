#!/usr/bin/env python3
"""Build SkyrimWarband.esp, its STRINGS files and SEQ file from esp/src/plugin.json.

The record layout follows what Creation Kit 1.6.1378.1 writes for the same records
(verified against the S-3/S-8 test plugin). No third-party packages are needed.

Usage:
    python tools/esp/build_esp.py [--out esp/build] [--forms data/SKSE/Plugins/SkyrimWarband/esp_forms.json]
"""
import argparse, json, os, struct, sys

FORM_VERSION = 44
VC = 0x357D                       # version control stamp written by CK
HEDR_VERSION = 1.71
LANGUAGES = ["english", "chinese", "french", "german", "italian", "japanese", "polish", "russian", "spanish"]

# Condition functions (CTDA)
GET_IN_FACTION = 71
GET_FACTION_RANK = 73
OP_EQ, OP_GE = 0, 3


def zstr(text):
    return text.encode("utf-8") + b"\0"


def sub(tag, data):
    return tag.encode("ascii") + struct.pack("<H", len(data)) + data


def record(tag, form_id, body, flags=0):
    return tag.encode("ascii") + struct.pack("<IIIIHH", len(body), flags, form_id, VC, FORM_VERSION, 0) + body


def group(label, gtype, content):
    if isinstance(label, str):
        label = label.encode("ascii")
    else:
        label = struct.pack("<I", label)
    return b"GRUP" + struct.pack("<I4sIII", 24 + len(content), label, gtype, VC, 0) + content


def ctda(func, param1, value, op=OP_EQ, run_on=0):
    # flags/op byte, 3 unused, float value, uint16 function, 2 unused, param1, param2, run on, reference, param3
    return sub("CTDA", struct.pack("<B3xfHHIIIIi", op << 5, value, func, 0, param1, 0, run_on, 0, -1))


class Strings:
    """Collects localized strings: kind is 'strings', 'dlstrings' or 'ilstrings'."""

    def __init__(self):
        self.next_id = 1
        self.items = {"strings": [], "dlstrings": [], "ilstrings": []}

    def add(self, kind, text):
        sid = self.next_id
        self.next_id += 1
        self.items[kind].append((sid, text))
        return sid

    @staticmethod
    def encode(kind, items):
        directory, blob = b"", b""
        for sid, text in items:
            directory += struct.pack("<II", sid, len(blob))
            raw = text.encode("utf-8") + b"\0"
            blob += raw if kind == "strings" else struct.pack("<I", len(raw)) + raw
        return struct.pack("<II", len(items), len(blob)) + directory + blob


def fid(text):
    value = int(text, 16)
    if not 0x800 <= value <= 0xFFF:
        sys.exit(f"form id {text} is outside the ESL range 0x800-0xFFF")
    return 0x01000000 | value     # master index 1 = this plugin (one master: Skyrim.esm)


def build(spec, lang):
    """Returns (esp_bytes, strings_by_kind, seq_bytes, forms). lang selects the translated text."""
    pick = lambda d: d.get(lang) or d["en"]
    st = Strings()
    forms = {}

    # ---------------------------------------------------------------- factions
    facts = b""
    for f in spec["factions"]:
        form_id = fid(f["id"])
        forms[f["edid"]] = f"0x{form_id & 0xFFFFFF:06X}"
        body = sub("EDID", zstr(f["edid"]))
        if "name" in f:
            body += sub("FULL", struct.pack("<I", st.add("strings", pick(f["name"]))))
        body += sub("DATA", struct.pack("<I", 0))
        body += sub("CRVA", bytes([1, 1]) + bytes(18))
        body += sub("VENV", bytes(12))
        facts += record("FACT", form_id, body)

    q, br, tp = spec["quest"], spec["branch"], spec["topic"]
    qid, bid, tid = fid(q["id"]), fid(br["id"]), fid(tp["id"])
    for x, v in ((q, qid), (br, bid), (tp, tid)):
        forms[x["edid"]] = f"0x{v & 0xFFFFFF:06X}"
    faction_id = {f["edid"]: fid(f["id"]) for f in spec["factions"]}

    # ---------------------------------------------------------------- topic + responses
    infos = b""
    first_info = int(spec["firstInfoId"], 16)
    previous = 0
    for i, r in enumerate(spec["responses"]):
        info_id = fid(hex(first_info + i))
        body = sub("ENAM", struct.pack("<I", 0))
        # PNAM = previous INFO in the topic. The engine orders responses by this chain;
        # several INFOs with PNAM 0 have no defined order (all members got the last, generic line).
        body += sub("PNAM", struct.pack("<I", previous))
        previous = info_id
        body += sub("CNAM", b"\0")
        # TRDT: emotion type, emotion value, unused, response number, unused, sound, flags, unused
        body += sub("TRDT", struct.pack("<II4sB3sIB3s", 0, 50, bytes(4), 1, bytes(3), 0, 1, bytes(3)))
        body += sub("NAM1", struct.pack("<I", st.add("ilstrings", pick(r))))
        body += sub("NAM2", b"\0")
        body += sub("NAM3", b"\0")
        body += ctda(GET_IN_FACTION, faction_id["SW_Warband"], 1.0)
        if "identity" in r:
            body += ctda(GET_IN_FACTION, faction_id[r["identity"]], 1.0)
        if r.get("minPostGrade") is not None:
            body += ctda(GET_FACTION_RANK, faction_id["SW_PostGrade"], float(r["minPostGrade"]), OP_GE)
        infos += record("INFO", info_id, body)
        forms[f"INFO:{r['id']}"] = f"0x{info_id & 0xFFFFFF:06X}"

    dial_body = sub("EDID", zstr(tp["edid"]))
    dial_body += sub("FULL", struct.pack("<I", st.add("strings", pick(tp["prompt"]))))
    dial_body += sub("PNAM", struct.pack("<f", 50.0))
    dial_body += sub("BNAM", struct.pack("<I", bid))
    dial_body += sub("QNAM", struct.pack("<I", qid))
    dial_body += sub("DATA", struct.pack("<I", 0))   # top-level, category: topic
    dial_body += sub("SNAM", b"CUST")
    dial_body += sub("TIFC", struct.pack("<I", len(spec["responses"])))
    dial = record("DIAL", tid, dial_body) + group(tid, 7, infos)

    # ---------------------------------------------------------------- quest (start game enabled, priority)
    qbody = sub("EDID", zstr(q["edid"]))
    qbody += sub("FULL", struct.pack("<I", st.add("strings", pick(q["name"]))))
    qbody += sub("DNAM", struct.pack("<HBB4sI", 0x0101, q["priority"], 0x81, bytes(4), 0))
    qbody += sub("NEXT", b"")
    qbody += sub("ANAM", struct.pack("<I", 0))
    quest = record("QUST", qid, qbody)

    # ---------------------------------------------------------------- branch
    bbody = sub("EDID", zstr(br["edid"])) + sub("QNAM", struct.pack("<I", qid))
    bbody += sub("TNAM", struct.pack("<I", 0)) + sub("DNAM", struct.pack("<I", 1)) + sub("SNAM", struct.pack("<I", tid))
    branch = record("DLBR", bid, bbody)

    groups = group("FACT", 0, facts) + group("DIAL", 0, dial) + group("QUST", 0, quest) + group("DLBR", 0, branch)
    record_count = len(spec["factions"]) + 1 + len(spec["responses"]) + 1 + 1 + 4  # + GRUP count is not included by CK
    next_object = max(int(f["id"], 16) for f in spec["factions"])
    next_object = max(next_object, first_info + len(spec["responses"]) - 1, int(q["id"], 16), int(br["id"], 16), int(tp["id"], 16)) + 1

    flags = 0
    if spec.get("localized"):
        flags |= 0x80
    if spec.get("light"):
        flags |= 0x200
    header = sub("HEDR", struct.pack("<fII", HEDR_VERSION, record_count, next_object))
    header += sub("CNAM", zstr("DEFAULT"))
    header += sub("MAST", zstr(spec["master"])) + sub("DATA", struct.pack("<Q", 0))
    header += sub("INTV", struct.pack("<I", 1))
    tes4 = b"TES4" + struct.pack("<IIIIHH", len(header), flags, 0, 0, FORM_VERSION, 0) + header

    esp = tes4 + groups
    strings = {k: Strings.encode(k, v) for k, v in st.items.items()}
    seq = struct.pack("<I", qid)
    return esp, strings, seq, forms


def main():
    root = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
    ap = argparse.ArgumentParser()
    ap.add_argument("--spec", default=os.path.join(root, "esp", "src", "plugin.json"))
    ap.add_argument("--out", default=os.path.join(root, "esp", "build"))
    ap.add_argument("--l10n-out", default=os.path.join(root, "esp", "build-zh-CN"))
    ap.add_argument("--forms", default=os.path.join(root, "data", "SKSE", "Plugins", "SkyrimWarband", "esp_forms.json"))
    args = ap.parse_args()

    spec = json.load(open(args.spec, encoding="utf-8"))
    name = os.path.splitext(spec["plugin"])[0]

    esp, strings_en, seq, forms = build(spec, "en")
    _, strings_zh, _, _ = build(spec, "zh")

    os.makedirs(os.path.join(args.out, "Strings"), exist_ok=True)
    os.makedirs(os.path.join(args.out, "SEQ"), exist_ok=True)
    open(os.path.join(args.out, spec["plugin"]), "wb").write(esp)
    open(os.path.join(args.out, "SEQ", name + ".seq"), "wb").write(seq)
    # Main mod: English text under every official language name (S-8: missing files show LOOKUP FAILED)
    for lang in LANGUAGES:
        for kind, data in strings_en.items():
            open(os.path.join(args.out, "Strings", f"{name}_{lang}.{kind.upper()}"), "wb").write(data)
    # Translation mod: Simplified Chinese
    os.makedirs(os.path.join(args.l10n_out, "Strings"), exist_ok=True)
    for kind, data in strings_zh.items():
        open(os.path.join(args.l10n_out, "Strings", f"{name}_chinese.{kind.upper()}"), "wb").write(data)

    json.dump({"plugin": spec["plugin"], "forms": forms}, open(args.forms, "w", encoding="utf-8"), indent=2)
    print(f"{spec['plugin']}: {len(esp)} bytes, {len(forms)} forms -> {args.out}")


if __name__ == "__main__":
    main()