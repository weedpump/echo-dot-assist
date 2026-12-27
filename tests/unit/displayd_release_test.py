#!/usr/bin/env python3
"""tools/check-displayd.py itself: an ARM32 ELF that carries the native DisplayD backend passes, and the ways a
release build loses it fail — no libc++, no AipcWrapper import, no AIPC event names, another machine — and a bundle
that carries a link-time stand-in fails.  The ELFs are made here from the few structures the checker reads, so this
runs on the unit jobs, where no ARM compiler and no firmware are.
"""
import os
import struct
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
CHECK = os.path.join(ROOT, "tools", "check-displayd.py")

IMPORTS = (
    "_ZN6amazon4util11AipcWrapperC1ENS_8aipcDefs16AipcServiceUuidsENS_15aceEventMgrDefs26AceEventMgrPuffinModuleIdsE",
    "_ZN6amazon4util11AipcWrapperD1Ev",
    "_ZN6amazon4util11AipcWrapper4initERKNSt3__110shared_ptrIS1_EE",
    "_ZN6amazon4util11AipcWrapper10initServerEi",
    "_ZN6amazon4util11AipcWrapper9sendEventENS0_17AipcWrapperEventsERNSt3__112basic_stringIcNS3_11char_traitsIcEENS3_9allocatorIcEEEERNS0_11AipcPayloadE",
    "_ZN6amazon4util11AipcPayloadC1ERKNSt3__112basic_stringIcNS2_11char_traitsIcEENS2_9allocatorIcEEEE",
    "_ZNSt3__15mutex4lockEv",
)
STRINGS = (b"RenderAPLTDocument", b"TimezoneChanged", b"displayStateChanged")
fails = 0


def check(what, ok, extra=""):
    global fails
    print(("ok   " if ok else "FAIL ") + what + ("" if ok else "\n     " + extra))
    fails += 0 if ok else 1


def elf32(needed=("libPuffinUtils.so", "libc++.so"), imports=IMPORTS, strings=STRINGS, machine=40):
    """A minimal ARM32 ELF: .dynstr, .dynsym, .dynamic, .shstrtab and the section table the checker reads."""
    dynstr = bytearray(b"\x00")
    name_at = {}

    def s(text):
        if text not in name_at:
            name_at[text] = len(dynstr)
            dynstr.extend(text.encode() + b"\x00")
        return name_at[text]

    # .dynamic: NEEDED entries, then DT_NULL
    dyn = b"".join(struct.pack("<II", 1, s(n)) for n in needed) + struct.pack("<II", 0, 0)
    # .dynsym: one undefined entry per import (shndx 0), then a defined backend entry and the terminator
    dynsym = b"".join(struct.pack("<IIIBBH", s(i), 0, 0, 0, 0, 0) for i in imports)
    dynsym += struct.pack("<IIIBBH", s("displayd_native_start"), 0, 0, 0x12, 0, 1)
    dynsym += struct.pack("<IIIBBH", 0, 0, 0, 0, 0, 0)
    payload = b"".join(strings)
    shstr = b"\x00.dynstr\x00.dynsym\x00.dynamic\x00.shstrtab\x00"
    blocks = [dynstr, dynsym, dyn, shstr, payload]
    data = bytearray(52)
    offs = []
    for b in blocks:
        while len(data) % 4:
            data.append(0)
        offs.append(len(data))
        data.extend(b)
    while len(data) % 4:
        data.append(0)
    shoff = len(data)
    names = [0, 1, 9, 17, 26, 35]          # .dynstr .dynsym .dynamic .shstrtab in shstr
    sects = [
        (0, 0, 0, 0, 0, 0, 0, 0, 0, 0),
        (names[1], 3, 0, 0, offs[0], len(dynstr), 0, 0, 1, 0),
        (names[2], 11, 0, 0, offs[1], len(dynsym), 1, 1, 4, 16),
        (names[3], 6, 0, 0, offs[2], len(dyn), 1, 0, 4, 8),
        (names[4], 3, 0, 0, offs[3], len(shstr), 0, 0, 1, 0),
        (names[5], 1, 0, 0, offs[4], len(payload), 0, 0, 1, 0),
    ]
    for s_ in sects:
        data.extend(struct.pack("<IIIIIIIIII", *s_))
    struct.pack_into("<4sBBBB8xHHIIIIIHHHHHH", data, 0,
                     b"\x7fELF", 1, 1, 1, 0, 2, machine, 1, 0, 0, shoff, 0, 52, 0, 0, 40, len(sects), 4)
    return bytes(data)


def run(path):
    return subprocess.run([sys.executable, CHECK, path], capture_output=True, text=True)


def bundle(entries):
    out = bytearray(b"HMOTA1\nversion 1.0\n")
    for name, body in entries:
        out.extend(("file %s 644 %d\n" % (name, len(body))).encode())
        out.extend(body)
    out.extend(b"end\n")
    return bytes(out)


with tempfile.TemporaryDirectory() as tmp:
    def write(name, data):
        p = os.path.join(tmp, name)
        open(p, "wb").write(data)
        return p

    r = run(write("good", elf32()))
    check("a backend-carrying ARM32 ELF passes", r.returncode == 0, r.stdout + r.stderr)
    for what, data in (
        ("no libc++ dependency", elf32(needed=("libPuffinUtils.so",))),
        ("no AipcWrapper import", elf32(imports=("_ZNSt3__15mutex4lockEv",))),
        ("no AIPC event names", elf32(strings=(b"something else",))),
        ("another machine", elf32(machine=3)),
    ):
        r = run(write("bad", data))
        check("%s fails" % what, r.returncode == 1 and "FAIL" in r.stdout, r.stdout + r.stderr)

    r = run(write("good.bundle", bundle([("hassmic", b"binary"), ("device.conf", b"x")])))
    check("a bundle without stand-ins passes", r.returncode == 0, r.stdout + r.stderr)
    r = run(write("stub.bundle", bundle([("hassmic", b"binary"), ("libc++.so", b"stub")])))
    check("a bundle carrying a link-time stand-in fails", r.returncode == 1 and "libc++.so" in r.stdout, r.stdout + r.stderr)

sys.exit(1 if fails else 0)
