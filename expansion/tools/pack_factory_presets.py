#!/usr/bin/env python3
# GPL-2.0-or-later. Builds the embedded factory bank from loose preset files.
#
#   python tools/pack_factory_presets.py presets/factory assets/FactoryPresets.xsfb
#   python tools/pack_factory_presets.py --check presets/factory assets/FactoryPresets.xsfb
#
# Input: every *.XseDev under the folder (sorted by relative path, case-insensitive).
# Each file must be an XSED7 document whose "\x80EDT" container holds a META v1
# sub-chunk (UTF-8 JSON) with a name (<= 24 chars), a known category, unique id and
# name. Output layout: see port/PresetFactory.h. --check exits 1 when the bank on
# disk is missing or differs from what the folder would produce (CI uses this).
import json, os, struct, sys

# == CategoryKeys in port/PresetMeta.h
CATEGORIES = {"pad", "texture", "scifi", "lead", "bass", "keys", "bell", "sequence", "strings", "percussion", "template"}
MAX_DOC = 8519680
FACTORY_PACK = "Xsynth 2000 Factory"


def u32(b, at):
    return struct.unpack_from("<I", b, at)[0]


def find_meta(doc):
    if len(doc) < 32 or doc[:8] != b"XSED\x07\x00\x00\x00" or u32(doc, 12) != len(doc):
        raise ValueError("not an XSED7 document (or size field wrong)")
    count, at = u32(doc, 20), 32
    for _ in range(min(count, 64)):
        name, length = doc[at:at + 4], u32(doc, at + 4)
        at += 8
        if at + length > len(doc):
            raise ValueError("chunk runs past the end")
        if name == b"\x80EDT":
            edit = doc[at:at + length]
            if len(edit) < 8 or u32(edit, 0) != 1:
                raise ValueError("bad EDT container")
            pos = 8
            for _ in range(u32(edit, 4)):
                sub, version, sublen = edit[pos:pos + 4], struct.unpack_from("<H", edit, pos + 4)[0], u32(edit, pos + 8)
                pos += 12
                if sub == b"META" and version == 1:
                    return json.loads(edit[pos:pos + sublen].decode("utf-8"))
                pos = (pos + sublen + 3) & ~3
            raise ValueError("EDT has no META v1")
        at = (at + length + 3) & ~3
    raise ValueError("no EDT container (save the preset with metadata)")


def collect(folder):
    files = []
    for root, _, names in os.walk(folder):
        for n in names:
            if n.lower().endswith(".xsedev"):
                files.append(os.path.join(root, n))
    files.sort(key=lambda p: os.path.relpath(p, folder).replace(os.sep, "/").lower())
    docs, ids, names, errors = [], {}, {}, []
    for path in files:
        rel = os.path.relpath(path, folder).replace(os.sep, "/")
        try:
            with open(path, "rb") as f:
                doc = f.read()
            if len(doc) > MAX_DOC:
                raise ValueError("larger than the plugin state cap")
            meta = find_meta(doc)
            name = meta.get("name", "")
            if not name or len(name) > 24:
                raise ValueError("name missing or longer than 24 characters")
            if meta.get("category") not in CATEGORIES:
                raise ValueError("unknown category %r" % meta.get("category"))
            if meta.get("pack", FACTORY_PACK) not in ("", FACTORY_PACK):
                raise ValueError("pack must be %r" % FACTORY_PACK)
            pid = meta.get("id", "")
            if not pid:
                raise ValueError("no id")
            if pid in ids:
                raise ValueError("id also used by " + ids[pid])
            if name.lower() in names:
                raise ValueError("name also used by " + names[name.lower()])
            ids[pid], names[name.lower()] = rel, rel
            docs.append(doc)
        except (ValueError, UnicodeDecodeError, json.JSONDecodeError, struct.error) as e:
            errors.append("%s: %s" % (rel, e))
    return docs, errors


def build(docs):
    out = bytearray(b"XSFB" + struct.pack("<III", 1, len(docs), 0))
    for d in docs:
        out += struct.pack("<I", len(d)) + d
        while len(out) % 4:
            out.append(0)
    return bytes(out)


def main(argv):
    check = "--check" in argv
    args = [a for a in argv if a != "--check"]
    if len(args) != 2:
        print(__doc__ or "usage: pack_factory_presets.py [--check] <folder> <bank.xsfb>")
        return 2
    folder, bank = args
    docs, errors = collect(folder)
    for e in errors:
        print("error:", e)
    if errors:
        return 1
    data = build(docs)
    if check:
        try:
            with open(bank, "rb") as f:
                same = f.read() == data
        except OSError:
            same = False
        print("%s: %d presets, %s" % (bank, len(docs), "up to date" if same else "STALE: run the packer"))
        return 0 if same else 1
    tmp = bank + ".tmp"
    with open(tmp, "wb") as f:
        f.write(data)
    os.replace(tmp, bank)
    print("wrote %s: %d presets, %d bytes" % (bank, len(docs), len(data)))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
