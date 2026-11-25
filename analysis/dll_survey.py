#!/usr/bin/env python3
"""Survey of the DLLs shipped next to RankingDaemon.exe: PDB path, imports, exports, strings."""
import os
import re
import struct
import sys

import pefile

BIN = r"D:\service\RankingDaemon\bin"
OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "dllsurvey.txt")
out = open(OUT, "w", encoding="utf-8")

for name in sorted(os.listdir(BIN)):
    if not name.lower().endswith(".dll"):
        continue
    path = os.path.join(BIN, name)
    pe = pefile.PE(path)
    data = open(path, "rb").read()
    out.write("\n" + "=" * 100 + "\n%s  (%d bytes)\n" % (name, len(data)) + "=" * 100 + "\n")
    fh, oh = pe.FILE_HEADER, pe.OPTIONAL_HEADER
    import datetime
    out.write("machine %#x  timestamp %s  linker %d.%d  imagebase %#x  SizeOfImage %#x  DllChar %#x\n" % (
        fh.Machine, datetime.datetime.utcfromtimestamp(fh.TimeDateStamp), oh.MajorLinkerVersion, oh.MinorLinkerVersion,
        oh.ImageBase, oh.SizeOfImage, oh.DllCharacteristics))
    out.write("sections: " + "  ".join("%s(%#x/%#x)" % (s.Name.rstrip(b"\0").decode(), s.Misc_VirtualSize, s.SizeOfRawData) for s in pe.sections) + "\n")
    if hasattr(pe, "DIRECTORY_ENTRY_DEBUG"):
        for d in pe.DIRECTORY_ENTRY_DEBUG:
            if d.struct.Type == 2:   # CODEVIEW
                cv = data[d.struct.PointerToRawData:d.struct.PointerToRawData + d.struct.SizeOfData]
                if cv[:4] in (b"NB10", b"RSDS"):
                    out.write("pdb: %s\n" % cv[cv.index(b"\0", 16 if cv[:4] == b"RSDS" else 12):].split(b"\0")[0].decode("latin1"))
    out.write("exports:\n")
    if hasattr(pe, "DIRECTORY_ENTRY_EXPORT"):
        for s in pe.DIRECTORY_ENTRY_EXPORT.symbols:
            out.write("   ord %3d  %s  rva %#x\n" % (s.ordinal, s.name.decode() if s.name else "", s.address))
    out.write("imports:\n")
    if hasattr(pe, "DIRECTORY_ENTRY_IMPORT"):
        for d in pe.DIRECTORY_ENTRY_IMPORT:
            funcs = [(i.name.decode() if i.name else "#%d" % i.ordinal) for i in d.imports]
            out.write("   %-18s %3d: %s\n" % (d.dll.decode(), len(funcs), ", ".join(funcs[:60]) + (" ..." if len(funcs) > 60 else "")))
    # strings
    out.write("strings (ascii >= 6, utf16 >= 5):\n")
    base = pe.OPTIONAL_HEADER.ImageBase
    seen = 0
    for m in re.finditer(rb"[\x20-\x7e]{6,}", data):
        try:
            rva = pe.get_rva_from_offset(m.start())
        except Exception:
            continue
        if rva is None:
            continue
        s = m.group().decode("ascii")
        if re.search(r"(\\\\|:\\\\|\.cpp|\.h\b|\.pdb|\.dll|\.xml|\.exe)", s) or re.match(r"^[A-Za-z][A-Za-z0-9_:<>~ ]{5,}$", s):
            out.write("   A %06x  %s\n" % (rva, s[:200]))
            seen += 1
            if seen > 1500:
                break
    for m in re.finditer(rb"(?:[\x20-\x7e]\x00){5,}", data):
        try:
            rva = pe.get_rva_from_offset(m.start())
        except Exception:
            continue
        if rva is None:
            continue
        out.write("   W %06x  %s\n" % (rva, m.group().decode("utf-16-le")[:200]))
        seen += 1
        if seen > 4000:
            break
    print(name, "strings", seen)
out.close()
print("wrote", OUT)
