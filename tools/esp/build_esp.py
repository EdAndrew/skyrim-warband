#!/usr/bin/env python3
"""Generate a Skyrim SE plugin (ESP/ESL), its SEQ file and STRINGS files from a JSON spec - no Creation Kit.

Supported records: GLOB, FACT, BOOK, QUST (start-game-enabled dialogue quest), DLBR (top-level branch),
DIAL (custom topic, hello / goodbye / idle; topics can share a branch via branchRef), INFO (responses with CTDA
conditions, chained through PNAM; flags; linkTo -> TCLT, e.g. with invisibleContinue for a two-part reply).
Conditions: GetInFaction, GetFactionRank, GetGlobalValue, GetRandomPercent; compare to a value or to a global. Layout verified field by field against
Creation Kit 1.6.1378.1 output. Extend with new record types using the specimen method
(see references/esp-generation.md).

    python build_esp.py plugin.json --out build/main --l10n-out build/l10n --forms build/esp_forms.json

Outputs:
    <out>/<Plugin>.esp, <out>/SEQ/<Plugin>.seq,
    <out>/Strings/<Plugin>_<language>.{STRINGS,DLSTRINGS,ILSTRINGS} for all 9 languages (English text),
    <l10n-out>/<code>/Strings/<Plugin>_<language>.* for every extra language present in the texts (e.g. zh -> chinese),
    forms map {EditorID: "0x000800"} for runtime lookups.
"""
import argparse, json, os, struct, sys

FORM_VERSION = 44
VC = 0x357D
HEDR_VERSION = 1.71
LANGUAGES = ["english", "chinese", "french", "german", "italian", "japanese", "polish", "russian", "spanish"]
LANG_CODES = {"en": "english", "zh": "chinese", "fr": "french", "de": "german", "it": "italian", "ja": "japanese",
              "pl": "polish", "ru": "russian", "es": "spanish"}
# Condition function indices verified against CK output (specimens: CK test plugin, Skyrim.esm INFO conditions).
# Add others only after checking a specimen (scripts/esp_dump.py --raw, uint16 at CTDA offset 8).
FUNCS = {"GetInFaction": 71, "GetFactionRank": 73, "GetGlobalValue": 74, "GetRandomPercent": 77,
         "GetPlayerTeammate": 453,   # 453 verified in My Home Is Your Home.esp (SE CK)
         "HasKeyword": 560}          # 560 verified in Skyrim.esm: all 625 INFO conditions on ActorTypeNPC (0x013794) and all 6 on ActorTypeAnimal (0x013798) use it
INFO_FLAGS = {"goodbye": 0x1, "random": 0x2, "sayOnce": 0x4, "randomEnd": 0x20, "invisibleContinue": 0x40}
# DIAL DATA: flags(1) category(1) subtype(2). Values written by the SE Creation Kit (vanilla records use older codes).
TOPIC_KINDS = {"custom": (0, 0, b"CUST"), "hello": (7, 0x4F, b"HELO"), "goodbye": (7, 0x4E, b"GBYE"), "idle": (7, 0x5E, b"IDLE")}
GLOBAL_TYPES = {"short": b"s", "long": b"l", "float": b"f"}
# Book models copied from Skyrim.esm: (MODL, INAM = STAT inventory art in Skyrim.esm, MODT texture hashes).
BOOK_MODELS = {
    "basicBook07": ("Clutter\\Books\\BasicBook07.nif", 0x00015417,
                    "020000000400000000000000a51e621e64647300b5139f09696656be64647300b5139f09cd6472c964647300b5139f09f4c8a2a364647300b5139f09"),
    "note02": ("Clutter\\Books\\Note02.nif", 0x0001541B,
               "020000000200000000000000c5d74c9464647300b5139f09ad43553b64647300b5139f09"),
}
OPS = {"==": 0, "!=": 1, ">": 2, ">=": 3, "<": 4, "<=": 5}


def die(msg):
    sys.exit("build_esp: " + msg)


def zstr(text):
    return text.encode("utf-8") + b"\0"


def sub(tag, data):
    if len(data) > 0xFFFF:
        return b"XXXX" + struct.pack("<HI", 4, len(data)) + tag.encode() + struct.pack("<H", 0) + data
    return tag.encode("ascii") + struct.pack("<H", len(data)) + data


def record(tag, form_id, body, flags=0):
    return tag.encode("ascii") + struct.pack("<IIIIHH", len(body), flags, form_id, VC, FORM_VERSION, 0) + body


class Counter:
    groups = 0
    records = 0


def group(label, gtype, content):
    Counter.groups += 1
    label = label.encode("ascii") if isinstance(label, str) else struct.pack("<I", label)
    return b"GRUP" + struct.pack("<I4sIII", 24 + len(content), label, gtype, VC, 0) + content


class Strings:
    def __init__(self, lang):
        self.lang, self.next_id = lang, 1
        self.items = {"strings": [], "dlstrings": [], "ilstrings": []}

    def add(self, kind, text):
        if isinstance(text, str):
            text = {"en": text}
        value = text.get(self.lang) or text["en"]
        sid = self.next_id
        self.next_id += 1
        self.items[kind].append((sid, value))
        return sid

    @staticmethod
    def encode(kind, items):
        directory, blob = b"", b""
        for sid, text in items:
            directory += struct.pack("<II", sid, len(blob))
            raw = text.encode("utf-8") + b"\0"
            blob += raw if kind == "strings" else struct.pack("<I", len(raw)) + raw
        return struct.pack("<II", len(items), len(blob)) + directory + blob


class Spec:
    def __init__(self, spec):
        self.spec = spec
        self.masters = [spec["master"]] if isinstance(spec.get("master"), str) else spec.get("masters", ["Skyrim.esm"])
        self.own_index = len(self.masters)
        self.light = spec.get("light", True)
        self.ids = {}
        for coll in ("globals", "factions", "books", "quests", "packages"):
            for x in spec.get(coll, []):
                self.register(x)
        for t in spec.get("topics", []):
            self.register(t)
            if t.get("kind", "custom") == "custom":
                if "branch" not in t and "branchRef" not in t:
                    die(f"topic {t['edid']}: custom topics need a branch (or branchRef to another topic's branch)")
                if "branch" in t:
                    self.register(t["branch"])
            first = int(t.get("firstInfoId", "0"), 16)
            for i, r in enumerate(t["responses"]):
                if "id" not in r:
                    if not first:
                        die(f"topic {t['edid']}: give responses an 'id' or the topic a 'firstInfoId'")
                    r["id"] = hex(first + i)
                self.register({"edid": f"INFO:{t['edid']}:{r.get('key', i)}", "id": r["id"]})

    def register(self, x):
        value = int(x["id"], 16)
        if self.light and not 0x800 <= value <= 0xFFF:
            die(f"{x['edid']}: {x['id']} outside the ESL range 0x800-0xFFF")
        if value in self.ids.values():
            die(f"{x['edid']}: duplicate form id {x['id']}")
        if x["edid"] in self.ids:
            die(f"duplicate EditorID {x['edid']}")
        self.ids[x["edid"]] = value

    def fid(self, ref):
        """Own EditorID -> full form ID; 'Master.esm|0x123456' -> master-indexed form ID."""
        if "|" in ref:
            plugin, local = ref.split("|")
            names = [m.lower() for m in self.masters]
            if plugin.strip().lower() not in names:
                die(f"{ref}: {plugin} is not a master of this plugin")
            return (names.index(plugin.strip().lower()) << 24) | int(local, 16)
        if ref not in self.ids:
            die(f"unknown EditorID {ref}")
        return (self.own_index << 24) | self.ids[ref]


def ctda(spec, cond):
    func = FUNCS.get(cond["func"])
    if func is None:
        die(f"unsupported condition function {cond['func']}")
    param = spec.fid(cond["form"]) if "form" in cond else int(cond.get("param", 0))
    op = OPS[cond.get("op", "==")]
    run_on = {"subject": 0, "target": 1}.get(cond.get("runOn", "subject"), 0)
    flags = (op << 5) | (1 if cond.get("or") else 0)
    if "valueGlobal" in cond:   # compare against a global variable: flag 0x04, value field holds the GLOB form ID
        flags |= 0x04
        value = struct.pack("<I", spec.fid(cond["valueGlobal"]))
    else:
        value = struct.pack("<f", float(cond.get("value", 1)))
    return sub("CTDA", struct.pack("<B3x4sHHIIIIi", flags, value, func, 0, param, 0, run_on, 0, -1))


def build_sandbox_package(spec, pk):
    """Sandbox package (instance of Skyrim.esm 'Sandbox' 0x01C254) around a reference alias of a quest.
    Byte layout copied from My Home Is Your Home.esp (SE CK); location type 8 = alias reference
    (verified against Skyrim.esm package 0x0174ED)."""
    body = sub("EDID", zstr(pk["edid"]))
    body += sub("PKDT", bytes.fromhex("0000000012000200fffe0000"))
    body += sub("PSDT", bytes.fromhex("ffff00ffff00000000000000"))
    for c in pk.get("conditions", []):
        body += ctda(spec, c)
    # QNAM owner quest: required to resolve an alias location (all 497 alias-location packages in Skyrim.esm have it;
    # without it the package has no location and the actor just stands there)
    body += sub("QNAM", struct.pack("<I", spec.fid(pk["quest"])))
    body += sub("PKCU", struct.pack("<III", 12, 0x0001C254, 10))   # 12 data inputs, template Sandbox, version 10
    body += sub("ANAM", zstr("Location")) + sub("PLDT", struct.pack("<III", 8, pk["aliasId"], pk.get("radius", 1200)))
    # Unlock on arrival, eating, sleeping, conversation, idle markers, sitting, special furniture, wandering,
    # preferred path only, ride horse
    for value in (0, 1, 1, 1, 1, 1, 1, 1, 0, 1):
        body += sub("ANAM", zstr("Bool")) + sub("CNAM", bytes([value]))
    body += sub("ANAM", zstr("Float")) + sub("CNAM", struct.pack("<f", 50.0))   # energy
    for idx in (0x00, 0x0E, 0x01, 0x03, 0x04, 0x05, 0x06, 0x1F, 0x07, 0x19, 0x1B, 0x1D):
        body += sub("UNAM", bytes([idx]))
    body += sub("XNAM", bytes([0x20]))
    for tag in ("POBA", "POEA", "POCA"):
        body += sub(tag, b"") + sub("INAM", struct.pack("<I", 0)) + sub("PDTO", bytes(8))
    return record("PACK", spec.fid(pk["edid"]), body)


def build(raw_spec, lang):
    spec = Spec(raw_spec)
    s = raw_spec
    st = Strings(lang)
    localized = s.get("localized", True)
    Counter.groups = Counter.records = 0

    def text(kind, value):
        if localized:
            return struct.pack("<I", st.add(kind, value))
        value = value if isinstance(value, str) else (value.get(lang) or value["en"])
        return zstr(value)

    out = b""
    globs = b""
    for gv in s.get("globals", []):
        gtype = GLOBAL_TYPES[gv.get("type", "short")]
        body = sub("EDID", zstr(gv["edid"])) + sub("FNAM", gtype) + sub("FLTV", struct.pack("<f", float(gv.get("value", 0))))
        globs += record("GLOB", spec.fid(gv["edid"]), body)
        Counter.records += 1
    if globs:
        out += group("GLOB", 0, globs)
    facts = b""
    for f in s.get("factions", []):
        body = sub("EDID", zstr(f["edid"]))
        if "name" in f:
            body += sub("FULL", text("strings", f["name"]))
        body += sub("DATA", struct.pack("<I", f.get("flags", 0)))
        body += sub("CRVA", bytes([1, 1]) + bytes(18))
        for rank in f.get("ranks", []):
            body += sub("RNAM", struct.pack("<I", rank["rank"]))
            if "male" in rank:
                body += sub("MNAM", text("strings", rank["male"]))
            if "female" in rank:
                body += sub("FNAM", text("strings", rank["female"]))
        body += sub("VENV", bytes(12))
        facts += record("FACT", spec.fid(f["edid"]), body)
        Counter.records += 1
    if facts:
        out += group("FACT", 0, facts)

    books = b""
    for bk in s.get("books", []):
        body = sub("EDID", zstr(bk["edid"])) + sub("OBND", bytes(12))
        body += sub("FULL", text("strings", bk["name"]))
        model = bk.get("model", "basicBook07")
        preset = BOOK_MODELS.get(model)
        if preset is None and "inventoryArt" not in bk:
            die(f"book {bk['edid']}: unknown model '{model}'; use one of {sorted(BOOK_MODELS)} or give model + inventoryArt (+ modt)")
        modl, inam, modt = preset if preset else (model, bk["inventoryArt"], bk.get("modt", ""))
        body += sub("MODL", zstr(modl))
        if modt:
            body += sub("MODT", bytes.fromhex(modt))
        body += sub("DESC", text("dlstrings", bk["text"]))
        keywords = [spec.fid(k) for k in bk.get("keywords", ["Skyrim.esm|0x0937A2"])]   # VendorItemBook
        if keywords:
            body += sub("KSIZ", struct.pack("<I", len(keywords))) + sub("KWDA", b"".join(struct.pack("<I", k) for k in keywords))
        body += sub("DATA", struct.pack("<B3xIIf", 0, 0xFFFFFFFF, int(bk.get("value", 25)), float(bk.get("weight", 1.0))))
        # INAM (inventory art, the high-poly model shown when the book is opened) is required:
        # without it the engine crashes in BookMenu (null pointer) when the book is read.
        body += sub("INAM", struct.pack("<I", spec.fid(inam) if isinstance(inam, str) else inam))
        body += sub("CNAM", struct.pack("<I", 0))
        books += record("BOOK", spec.fid(bk["edid"]), body)
        Counter.records += 1
    if books:
        out += group("BOOK", 0, books)

    dials, branches = b"", b""
    for t in s.get("topics", []):
        infos, previous = b"", 0
        generic_seen = False
        for r in t["responses"]:
            if not r.get("conditions"):
                generic_seen = True
            elif generic_seen and t.get("strictOrder", True):
                die(f"topic {t['edid']}: response {r.get('key')} has conditions but follows an unconditioned response; put fallbacks last")
            info_id = (spec.own_index << 24) | int(r["id"], 16)
            info_flags = 0
            for name in r.get("flags", []):
                info_flags |= INFO_FLAGS[name]
            body = sub("ENAM", struct.pack("<I", info_flags))
            body += sub("PNAM", struct.pack("<I", previous))   # chain = response order
            previous = info_id
            body += sub("CNAM", b"\0")
            if "linkTo" in r:   # TCLT: topic that follows this response (with invisibleContinue it plays without player input)
                body += sub("TCLT", struct.pack("<I", spec.fid(r["linkTo"])))
            body += sub("TRDT", struct.pack("<II4sB3sIB3s", 0, 50, bytes(4), 1, bytes(3), 0, 1, bytes(3)))
            body += sub("NAM1", text("ilstrings", r["text"]))
            body += sub("NAM2", b"\0") + sub("NAM3", b"\0")
            for c in r.get("conditions", []):
                body += ctda(spec, c)
            infos += record("INFO", info_id, body)
            Counter.records += 1
        kind = t.get("kind", "custom")
        category, subtype, snam = TOPIC_KINDS[kind]
        tid, qid = spec.fid(t["edid"]), spec.fid(t["quest"])
        body = sub("EDID", zstr(t["edid"]))
        if kind == "custom":
            body += sub("FULL", text("strings", t["prompt"]))
        body += sub("PNAM", struct.pack("<f", float(t.get("priority", 50))))
        if kind == "custom":
            body += sub("BNAM", struct.pack("<I", spec.fid(t["branch"]["edid"] if "branch" in t else t["branchRef"])))
        body += sub("QNAM", struct.pack("<I", qid))
        body += sub("DATA", struct.pack("<BBH", 0, category, subtype)) + sub("SNAM", snam)
        body += sub("TIFC", struct.pack("<I", len(t["responses"])))
        dials += record("DIAL", tid, body) + group(tid, 7, infos)
        Counter.records += 1
        if kind == "custom" and "branch" in t:
            bid = spec.fid(t["branch"]["edid"])
            bbody = sub("EDID", zstr(t["branch"]["edid"])) + sub("QNAM", struct.pack("<I", qid))
            bbody += sub("TNAM", struct.pack("<I", 0)) + sub("DNAM", struct.pack("<I", 1)) + sub("SNAM", struct.pack("<I", tid))
            branches += record("DLBR", bid, bbody)
            Counter.records += 1
    if dials:
        out += group("DIAL", 0, dials)

    packs = b""
    for pk in s.get("packages", []):
        packs += build_sandbox_package(spec, pk)
        Counter.records += 1
    if packs:
        out += group("PACK", 0, packs)

    quests, seq = b"", b""
    for q in s.get("quests", []):
        qid = spec.fid(q["edid"])
        body = sub("EDID", zstr(q["edid"]))
        if "name" in q:
            body += sub("FULL", text("strings", q["name"]))
        flags = q.get("flags", 0x0101 if q.get("startGameEnabled", True) else 0x0100)
        body += sub("DNAM", struct.pack("<HBB4sI", flags, q.get("priority", 50), q.get("dnamByte", 0x81), bytes(4), 0))
        aliases = q.get("aliases", [])
        body += sub("NEXT", b"") + sub("ANAM", struct.pack("<I", (max(a["id"] for a in aliases) + 1) if aliases else 0))
        for a in aliases:   # reference aliases, layout from My Home Is Your Home.esp
            body += sub("ALST", struct.pack("<I", a["id"])) + sub("ALID", zstr(a["name"]))
            body += sub("FNAM", struct.pack("<I", a.get("flags", 0x4102)))
            for p in a.get("packages", []):
                body += sub("ALPC", struct.pack("<I", spec.fid(p)))
            body += sub("VTCK", struct.pack("<I", 0)) + sub("ALED", b"")
        quests += record("QUST", qid, body)
        Counter.records += 1
        if q.get("startGameEnabled", True) and any(t["quest"] == q["edid"] for t in s.get("topics", [])):
            seq += struct.pack("<I", qid)
    if quests:
        out += group("QUST", 0, quests)
    if branches:
        out += group("DLBR", 0, branches)

    flags = (0x80 if localized else 0) | (0x200 if spec.light else 0)
    next_object = max(spec.ids.values()) + 1
    header = sub("HEDR", struct.pack("<fII", HEDR_VERSION, Counter.records + Counter.groups, next_object))
    header += sub("CNAM", zstr(s.get("author", "DEFAULT")))
    for m in spec.masters:
        header += sub("MAST", zstr(m)) + sub("DATA", struct.pack("<Q", 0))
    header += sub("INTV", struct.pack("<I", 1))
    tes4 = b"TES4" + struct.pack("<IIIIHH", len(header), flags, 0, 0, FORM_VERSION, 0) + header
    strings = {k: Strings.encode(k, v) for k, v in st.items.items()}
    forms = {k: f"0x{v:06X}" for k, v in spec.ids.items()}
    return tes4 + out, strings, seq, forms


def text_languages(node, found):
    if isinstance(node, dict):
        if "en" in node and all(isinstance(v, str) for v in node.values()):
            found.update(node.keys())
        for v in node.values():
            text_languages(v, found)
    elif isinstance(node, list):
        for v in node:
            text_languages(v, found)
    return found


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("spec")
    ap.add_argument("--out", required=True)
    ap.add_argument("--l10n-out", help="folder for translation mods (one subfolder per language code)")
    ap.add_argument("--forms", help="write EditorID -> local FormID map (JSON)")
    a = ap.parse_args()
    raw = json.load(open(a.spec, encoding="utf-8"))
    name = os.path.splitext(raw["plugin"])[0]
    esp, strings_en, seq, forms = build(raw, "en")
    os.makedirs(os.path.join(a.out, "Strings"), exist_ok=True)
    open(os.path.join(a.out, raw["plugin"]), "wb").write(esp)
    if seq:
        os.makedirs(os.path.join(a.out, "SEQ"), exist_ok=True)
        open(os.path.join(a.out, "SEQ", name + ".seq"), "wb").write(seq)
    if raw.get("localized", True):
        for lang in LANGUAGES:   # missing language files show LOOKUP FAILED, so ship English under every name
            for kind, data in strings_en.items():
                open(os.path.join(a.out, "Strings", f"{name}_{lang}.{kind.upper()}"), "wb").write(data)
        for code in sorted(text_languages(raw, set()) - {"en"}):
            if not a.l10n_out:
                break
            _, strings, _, _ = build(raw, code)
            folder = os.path.join(a.l10n_out, code, "Strings")
            os.makedirs(folder, exist_ok=True)
            for kind, data in strings.items():
                open(os.path.join(folder, f"{name}_{LANG_CODES[code]}.{kind.upper()}"), "wb").write(data)
    if a.forms:
        json.dump({"plugin": raw["plugin"], "forms": forms}, open(a.forms, "w", encoding="utf-8"), indent=2)
    print(f"{raw['plugin']}: {len(esp)} bytes, {len(forms)} forms, seq={len(seq) // 4} quest(s)")


if __name__ == "__main__":
    main()