"""Build stamp of the public bak_map_kcse.dll.

expected_stamp()  -> 40-hex SHA-1 over the compile inputs listed in public_source_files.txt
dll_stamp(path)   -> the stamp embedded in a DLL by build_plugin.bat public, or None

A packager refuses a DLL whose dll_stamp() differs from expected_stamp(): the DLL was built from other
sources than the ones in the tree (stale, or an unstamped / dev build).

Hash: for every listed .c/.cpp/.h/.bat file in sorted path order: path + NUL + content (CRLF -> LF, so a
git checkout with either line ending gives the same stamp) + NUL. Run as a script it prints the stamp.
"""
import hashlib
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
TOOLS = os.path.dirname(HERE)
LIST_FILE = os.path.join(HERE, "public_source_files.txt")
HASHED_EXT = (".c", ".cpp", ".h", ".bat")
_PREFIX = b"BAK_PUBLIC_BUILD_STAMP="
_RX = re.compile(re.escape(_PREFIX) + rb"([0-9a-f]{40})\x00")


def source_files():
    """Listed paths (relative to tools/, forward slashes)."""
    out = []
    with open(LIST_FILE, "r", encoding="utf-8") as f:
        for line in f:
            line = line.strip()
            if line and not line.startswith("#"):
                out.append(line.replace("\\", "/"))
    return out


def expected_stamp():
    h = hashlib.sha1()
    for rel in sorted(p for p in source_files() if p.lower().endswith(HASHED_EXT)):
        with open(os.path.join(TOOLS, *rel.split("/")), "rb") as f:
            data = f.read().replace(b"\r\n", b"\n")
        h.update(rel.encode("utf-8") + b"\0" + data + b"\0")
    return h.hexdigest()


def dll_stamp(path):
    with open(path, "rb") as f:
        m = _RX.search(f.read())
    return m.group(1).decode("ascii") if m else None


if __name__ == "__main__":
    if len(sys.argv) > 1:
        print(dll_stamp(sys.argv[1]) or "")
    else:
        print(expected_stamp())
