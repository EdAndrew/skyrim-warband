#!/usr/bin/env python3
"""List SKSE plugin DLLs of enabled MO2 mods (or a folder) with their declared runtime compatibility.

Usage:
    python skse_dll_info.py --mo2 E:/games/mo2 [--profile Default]
    python skse_dll_info.py --dll path/to/Plugin.dll
Output: one line per DLL. ind: 1 = address library (version independent), 2 = signatures,
4 = structs post-629, 8 = address library 1.6.1130+. compat = explicit runtime list.
"No SKSEPlugin_Version" means an old-style (SE 1.5.x) plugin that AE SKSE will not load.
"""
import argparse, glob, os, struct


def pe_exports(d):
    pe = struct.unpack_from("<I", d, 0x3C)[0]
    nsec = struct.unpack_from("<H", d, pe + 6)[0]
    optsz = struct.unpack_from("<H", d, pe + 20)[0]
    opt = pe + 24
    exp_rva = struct.unpack_from("<I", d, opt + 112)[0]
    secs = []
    for i in range(nsec):
        o = opt + optsz + i * 40
        secs.append((struct.unpack_from("<I", d, o + 12)[0], struct.unpack_from("<I", d, o + 8)[0], struct.unpack_from("<I", d, o + 20)[0]))

    def off(r):
        for va, vs, rp in secs:
            if va <= r < va + max(vs, 1):
                return r - va + rp
        raise ValueError("rva outside sections")

    exps = {}
    if exp_rva:
        e = off(exp_rva)
        _, nnames, afun, anames, aord = struct.unpack_from("<IIIII", d, e + 20)
        for i in range(nnames):
            o = off(struct.unpack_from("<I", d, off(anames) + 4 * i)[0])
            name = d[o:d.index(b"\0", o)].decode()
            ordn = struct.unpack_from("<H", d, off(aord) + 2 * i)[0]
            exps[name] = struct.unpack_from("<I", d, off(afun) + 4 * ordn)[0]
    return exps, off


def ver(v):
    return f"{v >> 24}.{(v >> 16) & 0xFF}.{(v >> 4) & 0xFFF}" if v else ""


def describe(path):
    d = open(path, "rb").read()
    exps, off = pe_exports(d)
    if "SKSEPlugin_Version" not in exps:
        return "no SKSEPlugin_Version (SE 1.5-style)" if "SKSEPlugin_Query" in exps else "not an SKSE plugin"
    o = off(exps["SKSEPlugin_Version"])
    _, plugin_ver = struct.unpack_from("<II", d, o)
    name = d[o + 8:o + 264].split(b"\0")[0].decode("latin1")
    ind_ex, ind = struct.unpack_from("<II", d, o + 772)
    compat = [ver(c) for c in struct.unpack_from("<16I", d, o + 780) if c] if ind == 0 else []
    kind = "address library (version independent)" if ind & 1 else "signatures" if ind & 2 else f"runtimes {compat}"
    return f"name={name} version={plugin_ver:#x} ind={ind} indEx={ind_ex} -> {kind}"


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--mo2")
    ap.add_argument("--profile", default="Default")
    ap.add_argument("--dll", nargs="*")
    a = ap.parse_args()
    files = []
    if a.dll:
        files = [(None, f) for f in a.dll]
    elif a.mo2:
        enabled = [l[1:].strip() for l in open(os.path.join(a.mo2, "profiles", a.profile, "modlist.txt"), encoding="utf-8") if l.startswith("+")]
        for m in enabled:
            for f in glob.glob(os.path.join(a.mo2, "mods", m, "SKSE", "Plugins", "*.dll")):
                files.append((m, f))
    for mod, f in files:
        try:
            info = describe(f)
        except Exception as e:
            info = f"error: {e}"
        print(f"{os.path.basename(f):<45} {info}" + (f"  [{mod}]" if mod else ""))


if __name__ == "__main__":
    main()