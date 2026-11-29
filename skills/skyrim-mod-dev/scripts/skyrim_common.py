#!/usr/bin/env python3
"""Shared helpers: MO2 virtual file lookup and plugin parsing (no third-party packages)."""
import os, struct, zlib


class MO2:
    """Resolves files the way MO2's virtual Data folder does (highest priority mod first)."""

    def __init__(self, root, profile="Default", game_data=None):
        self.root = root
        self.mods = os.path.join(root, "mods")
        prof = os.path.join(root, "profiles", profile)
        self.enabled_mods = [l[1:].strip() for l in open(os.path.join(prof, "modlist.txt"), encoding="utf-8") if l.startswith("+")]
        self.active = {l.strip()[1:].lower() for l in open(os.path.join(prof, "plugins.txt"), encoding="utf-8") if l.startswith("*")}
        lo = os.path.join(prof, "loadorder.txt")
        self.loadorder = [l.strip() for l in open(lo, encoding="utf-8") if l.strip() and not l.startswith("#")] if os.path.exists(lo) else []
        self.game_data = game_data

    def locate(self, rel, skip_mods=()):
        for m in self.enabled_mods:
            if m in skip_mods:
                continue
            f = os.path.join(self.mods, m, rel)
            if os.path.exists(f):
                return f, m
        if self.game_data:
            f = os.path.join(self.game_data, rel)
            if os.path.exists(f):
                return f, "<Data>"
        return None, None

    def active_plugins(self):
        base = ["Skyrim.esm", "Update.esm", "Dawnguard.esm", "HearthFires.esm", "Dragonborn.esm"]
        return [p for p in self.loadorder if p in base or p.lower() in self.active or p.lower().startswith("cc")]


def subrecords(body):
    out, i, big = [], 0, None
    while i + 6 <= len(body):
        t = body[i:i + 4]
        s = struct.unpack_from("<H", body, i + 4)[0]
        if t == b"XXXX":
            big = struct.unpack_from("<I", body, i + 6)[0]
            i += 10
            continue
        if big is not None:
            s, big = big, None
        out.append((t, body[i + 6:i + 6 + s]))
        i += 6 + s
    return out


def pack_subrecords(subs):
    out = b""
    for t, v in subs:
        if len(v) > 0xFFFF:
            out += b"XXXX" + struct.pack("<HI", 4, len(v)) + t + struct.pack("<H", 0) + v
        else:
            out += t + struct.pack("<H", len(v)) + v
    return out


class Plugin:
    def __init__(self, path):
        self.path = path
        self.data = open(path, "rb").read()
        d = self.data
        if d[:4] != b"TES4":
            raise ValueError(f"{path}: not a plugin")
        self.flags = struct.unpack_from("<I", d, 8)[0]
        self.header_size = struct.unpack_from("<I", d, 4)[0]
        self.header = subrecords(d[24:24 + self.header_size])
        self.masters = [v.split(b"\0")[0].decode("latin1") for t, v in self.header if t == b"MAST"]
        self.name = os.path.basename(path)

    localized = property(lambda self: bool(self.flags & 0x80))
    light = property(lambda self: bool(self.flags & 0x200))

    def owner(self, form_id):
        idx = form_id >> 24
        return self.masters[idx] if idx < len(self.masters) else self.name

    def records(self, types=None):
        """Yields (type, formID, flags, body) with decompressed bodies. types: optional set of b'TYPE' to scan."""
        d = self.data
        stack = [(24 + self.header_size, len(d))]
        while stack:
            s, e = stack.pop()
            j, inner = s, []
            while j < e:
                if d[j:j + 4] == b"GRUP":
                    g = struct.unpack_from("<I", d, j + 4)[0]
                    label, gtype = d[j + 8:j + 12], struct.unpack_from("<I", d, j + 12)[0]
                    if not (gtype == 0 and types and label not in types):
                        inner.append((j + 24, j + g))
                    j += g
                    continue
                sz, rf, rid = struct.unpack_from("<III", d, j + 4)
                body = d[j + 24:j + 24 + sz]
                if rf & 0x40000:
                    try:
                        body = zlib.decompress(body[4:])
                    except zlib.error:
                        body = b""
                yield d[j:j + 4], rid, rf, body
                j += 24 + sz
            stack.extend(reversed(inner))


def read_strings(path):
    """Returns {id: bytes} for .STRINGS / .DLSTRINGS / .ILSTRINGS."""
    b = open(path, "rb").read()
    n, _ = struct.unpack_from("<II", b, 0)
    base = 8 + n * 8
    plain = path.upper().endswith(".STRINGS")
    out = {}
    for i in range(n):
        sid, off = struct.unpack_from("<II", b, 8 + i * 8)
        q = base + off
        if plain:
            out[sid] = b[q:b.find(b"\0", q)]
        else:
            ln = struct.unpack_from("<I", b, q)[0]
            out[sid] = b[q + 4:q + 4 + ln].rstrip(b"\0")
    return out


def write_strings(path, items):
    """items: list of (id, str). Format chosen from the extension."""
    plain = path.upper().endswith(".STRINGS")
    directory, blob = b"", b""
    for sid, text in items:
        directory += struct.pack("<II", sid, len(blob))
        raw = text.encode("utf-8") + b"\0"
        blob += raw if plain else struct.pack("<I", len(raw)) + raw
    open(path, "wb").write(struct.pack("<II", len(items), len(blob)) + directory + blob)
