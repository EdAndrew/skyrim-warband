#!/usr/bin/env python3
"""Regenerate the report dialogue in esp/src/plugin.json from posts.json and esp/src/report_lines.json.

Topic SW_ReportTopic ("[Warband] Report your post."): one post introduction per generic post (condition SW_Post == num),
then one generic introduction per post type (SW_Post == type code, written by the DLL for posts without a number,
i.e. posts added or renamed by a plan file), then the unassigned line; flag invisibleContinue, linked to
SW_ReportPersona. Topic SW_ReportPersona: one personal line per identity faction, then a generic line.
Run after changing posts, post names or the lines; then rebuild.

INFO FormIDs are stable: a response keeps the id it already has in plugin.json (by key); new responses get the
next free id in 0x940-0x9FF.

    python tools/esp/gen_report_dialogue.py            # rewrite plugin.json
    python tools/esp/gen_report_dialogue.py --check    # exit 1 when plugin.json is out of date (run by the build)
"""
import json, os, sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
DATA = os.path.join(ROOT, "data", "SKSE", "Plugins", "SkyrimWarband")
load = lambda p: json.load(open(p, encoding="utf-8"))

spec_path = os.path.join(ROOT, "esp", "src", "plugin.json")
spec = load(spec_path)
lines = load(os.path.join(ROOT, "esp", "src", "report_lines.json"))
posts = load(os.path.join(DATA, "presets", "default", "posts.json"))["posts"]
units = {u["id"]: u for u in load(os.path.join(DATA, "presets", "default", "units.json"))["units"]}
zh = load(os.path.join(ROOT, "localization", "zh-CN", "SKSE", "Plugins", "SkyrimWarband", "lang", "zh-CN", "data.json"))


def title(post):
    o = lines["introOverrides"].get(post["id"])
    if o:
        return o
    unit = units[post["unit"]]
    en_post, en_unit = post["name"], unit["name"]
    zh_unit = zh.get(f"unit.{post['unit']}.name", unit["name"])
    if post.get("type") == "guard":   # the guard leads her squad
        return {"en": f"Shieldguard and leader of the {en_unit}", "zh": zh_unit + "近卫兼队长"}
    en = f"{en_post}, {en_unit}"
    zh_post = lines["roleSuffixZh"].get(post.get("role", ""), zh.get(f"post.{post['id']}.name", post["name"]))
    return {"en": en, "zh": zh_unit + zh_post}


tmpl = lines["introTemplate"]
intros = []
for post in sorted(posts, key=lambda p: p["num"]):
    if post.get("grade") == "supreme":
        continue   # the Commander does not report to herself
    t = title(post)
    intros.append({
        "key": f"intro.{post['id']}",
        "post": post["id"],
        "flags": ["invisibleContinue"],
        "linkTo": "SW_ReportPersona",
        "text": {k: tmpl[k].replace("{title}", t[k]) for k in ("en", "zh")},
        "conditions": [{"func": "GetInFaction", "form": "SW_Warband", "value": 1},
                       {"func": "GetFactionRank", "form": "SW_Post", "value": post["num"]}],
    })
# generic line per post type: posts without a number (plan files) write SW_Post = type code
for name, pt in lines["postTypes"].items():
    if name == "commander":
        continue
    intros.append({
        "key": f"intro.type.{name}",
        "flags": ["invisibleContinue"],
        "linkTo": "SW_ReportPersona",
        "text": {k: tmpl[k].replace("{title}", pt[k]) for k in ("en", "zh")},
        "conditions": [{"func": "GetInFaction", "form": "SW_Warband", "value": 1},
                       {"func": "GetFactionRank", "form": "SW_Post", "value": pt["code"]}],
    })
intros.append({"key": "intro.unassigned", "flags": ["invisibleContinue"], "linkTo": "SW_ReportPersona",
               "text": lines["unassigned"], "conditions": [{"func": "GetInFaction", "form": "SW_Warband", "value": 1}]})

persona = [{"key": "persona." + p["identity"][6:].lower(), "text": {"en": p["en"], "zh": p["zh"]},
            "conditions": [{"func": "GetInFaction", "form": "SW_Warband", "value": 1}, {"func": "GetInFaction", "form": p["identity"], "value": 1}]}
           for p in lines["persona"]]
persona.append({"key": "persona.generic", "text": lines["personaFallback"], "conditions": [{"func": "GetInFaction", "form": "SW_Warband", "value": 1}]})

report = next(t for t in spec["topics"] if t["edid"] == "SW_ReportTopic")

# stable INFO ids: keep the id of every existing response (by key); new ones from 0x940
first = int(report.get("firstInfoId", "0x840"), 16)
old_ids = {r["key"]: int(r["id"], 16) if "id" in r else first + i for i, r in enumerate(report["responses"])}


def all_ids(node, out):
    if isinstance(node, dict):
        for k, v in node.items():
            if k in ("id", "firstInfoId") and isinstance(v, str) and v.startswith("0x"):
                out.add(int(v, 16))
            all_ids(v, out)
    elif isinstance(node, list):
        for v in node:
            all_ids(v, out)
    return out


used = all_ids(spec, set()) | set(old_ids.values())
persona_topic = next((t for t in spec["topics"] if t["edid"] == "SW_ReportPersona"), None)
if persona_topic:
    pf = int(persona_topic.get("firstInfoId", "0x880"), 16)
    used |= {pf + i for i in range(len(persona_topic["responses"]) + 1)}
free = (i for i in range(0x940, 0xA00) if i not in used)
for r in intros:
    r["id"] = "0x%X" % (old_ids[r["key"]] if r["key"] in old_ids else next(free))
report["responses"] = intros
report["firstInfoId"] = "0x840"
others = [t for t in spec["topics"] if t["edid"] not in ("SW_ReportTopic", "SW_ReportPersona")]
spec["topics"] = [report, {
    "edid": "SW_ReportPersona", "id": "0x834", "quest": report["quest"], "branchRef": report["branch"]["edid"],
    "prompt": {"en": "(continue)", "zh": "（继续）"}, "firstInfoId": "0x880", "responses": persona}] + others
spec["_comment"] = ("Source of SkyrimWarband.esp, built by tools/esp/build_esp.py. FormIDs are fixed. The report topics are "
                    "generated by tools/esp/gen_report_dialogue.py from posts.json and esp/src/report_lines.json - edit those, not this section.")
text = json.dumps(spec, ensure_ascii=False, indent=2) + "\n"
if "--check" in sys.argv:
    # build-time guard: the report topics in plugin.json must be exactly what posts.json + report_lines.json produce
    current = open(spec_path, encoding="utf-8", newline="").read().replace("\r\n", "\n")
    if current != text:
        sys.exit("gen_report_dialogue: esp/src/plugin.json is out of date - run tools/esp/gen_report_dialogue.py and commit the result")
    print("report dialogue is up to date")
    sys.exit(0)
with open(spec_path, "w", encoding="utf-8", newline="\n") as f:
    f.write(text)
print(f"{len(intros)} post introductions, {len(persona)} personal lines")
for r in intros[:3] + intros[-3:]:
    print("  ", r["key"], "|", r["text"]["zh"], "|", r["text"]["en"])