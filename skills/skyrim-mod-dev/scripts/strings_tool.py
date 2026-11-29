#!/usr/bin/env python3
"""Read, export, import and diff Skyrim STRINGS files.

    python strings_tool.py show Plugin_english.ILSTRINGS
    python strings_tool.py export Plugin_english.STRINGS out.json
    python strings_tool.py import in.json Plugin_chinese.STRINGS      # json: {"id": "text"}
    python strings_tool.py diff Plugin_english.STRINGS Plugin_chinese.STRINGS   # ids missing on either side
"""
import json, os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from skyrim_common import read_strings, write_strings


def main():
    if len(sys.argv) < 3:
        print(__doc__)
        return
    cmd = sys.argv[1]
    if cmd == "show":
        for sid, s in sorted(read_strings(sys.argv[2]).items()):
            print(f"{sid:#08x}  {s.decode('utf-8', 'replace')}")
    elif cmd == "export":
        data = {str(k): v.decode("utf-8", "replace") for k, v in sorted(read_strings(sys.argv[2]).items())}
        json.dump(data, open(sys.argv[3], "w", encoding="utf-8"), ensure_ascii=False, indent=1)
    elif cmd == "import":
        data = json.load(open(sys.argv[2], encoding="utf-8"))
        write_strings(sys.argv[3], sorted((int(k), v) for k, v in data.items()))
    elif cmd == "diff":
        a, b = read_strings(sys.argv[2]), read_strings(sys.argv[3])
        print("only in first:", sorted(set(a) - set(b)))
        print("only in second:", sorted(set(b) - set(a)))
        print("common:", len(set(a) & set(b)))


if __name__ == "__main__":
    main()
