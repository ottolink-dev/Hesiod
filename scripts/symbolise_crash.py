#!/usr/bin/env python3
"""Turn the addresses of a Windows crash report into function names.

    python scripts/symbolise_crash.py hesiod.map report.txt

hesiod.map has to come from the very build that crashed: the "symbols-..."
artifact of the workflow run that made it, or build/bin for a local build. The
report is read from standard input when no file is given.
"""
import argparse
import bisect
import ctypes
import re
import sys

SYMBOL = re.compile(r"^\s[0-9a-f]{4}:[0-9a-f]{8}\s+(\S+)\s+([0-9a-f]{16})\s")
BASE = re.compile(r"Preferred load address is ([0-9a-f]+)")
PLACE = re.compile(r"\bhesiod\.exe\+0x([0-9a-f]+)", re.IGNORECASE)


def load_map(lines):
    base, symbols = 0, []
    for line in lines:
        if match := BASE.search(line):
            base = int(match[1], 16)
        elif match := SYMBOL.match(line):
            address = int(match[2], 16)
            if address > base:  # absolute symbols are listed at 0
                symbols.append((address - base, match[1]))
    if not symbols:
        raise ValueError("No symbols found: is this a linker map file?")
    return sorted(symbols)


def demangle(name):
    if sys.platform != "win32" or not name.startswith("?"):
        return name
    buffer = ctypes.create_string_buffer(2048)
    # 0x1000: the name only, without return type and arguments
    ok = ctypes.windll.dbghelp.UnDecorateSymbolName(name.encode(), buffer, 2048, 0x1000)
    return buffer.value.decode(errors="replace") if ok else name


def find(symbols, offset):
    index = bisect.bisect_right(symbols, (offset, "\uffff")) - 1
    if index < 0:
        return None
    start, name = symbols[index]
    return f"{demangle(name)} +0x{offset - start:x}"


def symbolise(symbols, lines):
    first = True
    for line in lines:
        line = line.rstrip("\n")
        if match := PLACE.search(line):
            # every frame but the first is a return address: the call is just before
            offset = int(match[1], 16) - (0 if first else 1)
            if name := find(symbols, offset):
                line += f"  {name}"
        if re.search(r"\+0x[0-9a-f]+", line):
            first = False
        yield line


def main():
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("map", type=argparse.FileType(encoding="utf-8", errors="replace"))
    parser.add_argument("report", nargs="?", default=sys.stdin,
                        type=argparse.FileType(encoding="utf-8", errors="replace"))
    args = parser.parse_args()
    symbols = load_map(args.map)
    sys.stdout.reconfigure(errors="replace")
    for line in symbolise(symbols, args.report):
        print(line)


if __name__ == "__main__":
    main()
