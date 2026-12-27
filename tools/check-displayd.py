#!/usr/bin/env python3
"""The native DisplayD backend in a built hassmic, for the Cheesecake matrix (Makefile DISPLAYD).

`make STUBS=1` is what CI builds, and it used to leave displayd_native.cpp out: the release then had no
displayd_native_start, DisplayD never got a render, the matrix stayed dark and the Lights page's matrix settings
did not exist.  This checks a built binary for the backend instead of trusting the build flags:

  check-displayd.py BINARY [BUNDLE...]

The binary must be an ARM32 executable, name libPuffinUtils.so and libc++.so among its dynamic dependencies (the
stock libraries displayd_native.cpp is linked against; with STUBS=1 stand-ins with the same SONAMEs), import the
Amazon AipcWrapper/AipcPayload methods it calls, and carry the backend's AIPC event names.  A bundle given too must
not contain any of those stock libraries: the stand-ins are link-time only and never go to the Echo.

Exit 0 when all holds, 1 with a line per finding otherwise.
"""
import os
import struct
import sys

EM_ARM = 40
ET_EXEC, ET_DYN = 2, 3
SHT_DYNAMIC, SHT_DYNSYM, SHT_SYMTAB = 6, 11, 2
DT_NEEDED, DT_NULL = 1, 0

REQUIRED_NEEDED = ("libPuffinUtils.so", "libc++.so")
REQUIRED_IMPORTS = (
    "_ZN6amazon4util11AipcWrapperC1ENS_8aipcDefs16AipcServiceUuidsENS_15aceEventMgrDefs26AceEventMgrPuffinModuleIdsE",
    "_ZN6amazon4util11AipcWrapperD1Ev",
    "_ZN6amazon4util11AipcWrapper4initERKNSt3__110shared_ptrIS1_EE",
    "_ZN6amazon4util11AipcWrapper10initServerEi",
    "_ZN6amazon4util11AipcWrapper9sendEventENS0_17AipcWrapperEventsERNSt3__112basic_stringIcNS3_11char_traitsIcEENS3_9allocatorIcEEEERNS0_11AipcPayloadE",
    "_ZN6amazon4util11AipcPayloadC1ERKNSt3__112basic_stringIcNS2_11char_traitsIcEENS2_9allocatorIcEEEE",
    "_ZNSt3__15mutex4lockEv",
)
# AIPC event names displayd_native.cpp sends; a binary built without it has none of them
REQUIRED_STRINGS = (b"RenderAPLTDocument", b"TimezoneChanged", b"displayStateChanged")
# Link-time stand-ins that must never be packed into a bundle (basenames)
STUB_LIBS = ("libPuffinUtils.so", "libc++.so", "libunwind.so")

fails = 0


def fail(what):
    global fails
    fails += 1
    print("FAIL " + what)


def ok(what):
    print("ok   " + what)


class Elf32:
    """The little-endian ARM32 ELF's section table, dynamic dependencies and dynamic symbols."""

    def __init__(self, path):
        self.data = open(path, "rb").read()
        d = self.data
        if d[:4] != b"\x7fELF":
            raise ValueError("not an ELF file")
        if d[4] != 1 or d[5] != 1:
            raise ValueError("not a 32-bit little-endian ELF")
        e_type, e_machine = struct.unpack_from("<HH", d, 16)
        self.type, self.machine = e_type, e_machine
        shoff, = struct.unpack_from("<I", d, 32)
        shentsize, shnum, shstrndx = struct.unpack_from("<HHH", d, 46)
        self.sections = []
        for i in range(shnum):
            off = shoff + i * shentsize
            self.sections.append(struct.unpack_from("<IIIIIIIIII", d, off))
        base = self.sections[shstrndx][4]
        self.names = {}
        for s in self.sections:
            n = self.data[base + s[0]:self.data.index(b"\x00", base + s[0])]
            self.names[n.decode("latin-1")] = s

    def section(self, name):
        return self.names.get(name)

    def dynamic_needed(self):
        s = self.section(".dynamic")
        if not s:
            return []
        off, size = s[4], s[5]
        strs = self.section(".dynstr")
        base = strs[4]
        out = []
        for p in range(off, off + size, 8):
            tag, val = struct.unpack_from("<II", self.data, p)
            if tag == DT_NULL:
                break
            if tag == DT_NEEDED:
                out.append(self.data[base + val:self.data.index(b"\x00", base + val)].decode("latin-1"))
        return out

    def undefined_symbols(self, section):
        s = self.section(section)
        if not s:
            return set()
        off, size, link = s[4], s[5], s[6]
        strs = self.sections[link][4]
        out = set()
        for p in range(off, off + size, 16):
            st_name, _, _, _, _, st_shndx = struct.unpack_from("<IIIBBH", self.data, p)
            if st_shndx == 0 and st_name:
                out.add(self.data[strs + st_name:self.data.index(b"\x00", strs + st_name)].decode("latin-1"))
        return out


def check_binary(path):
    if not os.path.isfile(path):
        fail("%s: no such file" % path)
        return
    try:
        elf = Elf32(path)
    except (ValueError, struct.error, IndexError) as e:
        fail("%s: %s" % (path, e))
        return
    if elf.machine != EM_ARM or elf.type not in (ET_EXEC, ET_DYN):
        fail("%s: not an ARM32 executable (machine %d, type %d)" % (path, elf.machine, elf.type))
        return
    needed = elf.dynamic_needed()
    for lib in REQUIRED_NEEDED:
        (ok if lib in needed else fail)("%s: needs %s" % (path, lib))
    imports = elf.undefined_symbols(".dynsym")
    missing = [s for s in REQUIRED_IMPORTS if s not in imports]
    if missing:
        for s in missing[:3]:
            fail("%s: imports %s" % (path, s))
    else:
        ok("%s: imports the AipcWrapper methods (native DisplayD backend)" % path)
    absent = [s for s in REQUIRED_STRINGS if s not in elf.data]
    if absent:
        fail("%s: carries no %s (displayd_native.cpp missing)" % (path, absent[0].decode()))
    else:
        ok("%s: carries the AIPC event names" % path)


def check_bundle(path):
    """HMOTA1's header names each packed file; a stub library must not be among them."""
    data = open(path, "rb").read()
    if not data.startswith(b"HMOTA1\n"):
        fail("%s: not an update bundle" % path)
        return
    pos = data.find(b"\n") + 1          # HMOTA1
    pos = data.find(b"\n", pos) + 1     # version ...
    packed = 0
    while pos < len(data):
        end = data.find(b"\n", pos)
        if end < 0:
            fail("%s: truncated bundle" % path)
            return
        line = data[pos:end].decode("latin-1")
        pos = end + 1
        if line == "end":
            break
        parts = line.split()
        if len(parts) != 4 or parts[0] != "file":
            fail("%s: unreadable bundle entry %r" % (path, line))
            return
        name, size = parts[1], int(parts[3])
        if os.path.basename(name) in STUB_LIBS:
            fail("%s: carries the link-time stand-in %s" % (path, name))
        packed += 1
        pos += size
    else:
        fail("%s: bundle has no end" % path)
        return
    ok("%s: %d files, no link-time stand-ins" % (path, packed))


def main(argv):
    if len(argv) < 2:
        print(__doc__.strip().splitlines()[-1])
        return 2
    for path in argv[1:]:
        if path.endswith(".bundle"):
            check_bundle(path)
        else:
            check_binary(path)
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
