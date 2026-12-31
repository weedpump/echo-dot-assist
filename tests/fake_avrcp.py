#!/usr/bin/env python3
"""AVRCP metadata protocol tests (a2dp.c): a fake Bluetooth phone behind build/hassmic-host-clock's HCI device
(HASSMIC_BT_DEV, like fake_hfp.py), with the clock display's LED files and an independent font fixture.

Covered: request bytes for RegisterNotification (EVENT_TRACK_CHANGED with playback interval) and
GetElementAttributes (all-zero current-track identifier), INTERIM -> CHANGED -> re-registration keeping the
notification transaction label across INTERIM, malformed replies, a track change, a disconnected source, and that
a model without the matrix display sends no metadata requests at all."""
import asyncio, json, os, shutil, signal, struct, subprocess, sys, tempfile, time
os.environ.setdefault("HASSMIC_LOG_TOPICS", "all")
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from fake_hfp import Phone, PHONE, wait

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PORT = 17110

def check(cond, what):
    print(("ok   " if cond else "FAIL ") + what)
    if not cond: check.failed = True
check.failed = False

def avctp_response(label, code, pdu, params=b""):
    """AVRCP vendor-dependent response: AVCTP header, code, PANEL, 0x001958 company id, PDU, parameter length."""
    avc = bytes([code, 0x48, 0x00, 0x00, 0x19, 0x58, pdu, 0x00, len(params) >> 8, len(params) & 255]) + params
    return bytes([(label << 4) | 2, 0x11, 0x0e]) + avc

def avctp_request(p):
    """Parse an AVCTP command from the Echo: dict or None."""
    if len(p) < 13: return None
    return {"raw": p, "label": p[0] >> 4, "type": p[0] & 3, "profile": p[1:3], "code": p[3],
            "vendor": (p[5], p[6], p[7], p[8]), "pdu": p[9], "plen": p[11] << 8 | p[12], "params": p[13:]}


def _own_glyphs():
    table = {
        "%": (5, "##..#" "#..##" "..#.." ".#.##" "#..##"),
        "\u2191": (3, ".#." "###" ".#." ".#." ".#."),
        "\u2193": (3, ".#." ".#." ".#." "###" ".#."),
        "\u23f8": (5, "##.##" "##.##" "##.##" "##.##" "##.##"),
        "\U0001f32b": (7, ".#.#.#." "......." "#.#.#.#" "......." ".#.#.#."),
    }
    out = {}
    for ch, (w, rows) in table.items():
        cols = [0] * w
        for r in range(5):
            for c in range(w):
                if rows[r * w + c] == '#': cols[c] |= 1 << r
        out[ch] = (w, cols)
    return out

def load_font():
    chars = json.load(open(f"{ROOT}/tests/unit/display_font.json"))[0]["Characters"]
    font = {}
    for k, dots in chars.items():
        if len(k) != 1 or k in ("\ufe0e", "\ufe0f"): continue
        cols = [0] * max((i // 5 for i in dots), default=-1)
        cols = [0] * (len(cols) + 1) if dots else [0, 0]
        for i in dots: cols[i // 5] |= 1 << (i % 5)
        font[k] = (len(cols), cols)
    for k, v in _own_glyphs().items(): font.setdefault(k, v)
    return font

FONT = load_font()

def canvas_of(leds):
    frames = [open(f"{leds}/aw21036:frame_{n}/frame").read().split("\n")[0] for n in range(3)]
    if any(len(f) != 72 for f in frames): return None
    cv = [["."] * 21 for _ in range(5)]
    for r in range(5):
        for c in range(21):
            chip, ch = divmod(c * 5 + r + 1, 36)
            v = int(frames[chip][ch * 2:ch * 2 + 2], 16)
            if v not in (0, 0x6f): return None
            if v: cv[r][c] = "#"
    return ["".join(row) for row in cv]

def expected_of(text):
    glyphs, width = [], 0
    for ch in text:
        g = FONT.get(ch) or FONT.get(ch.upper()) or FONT.get("?") or FONT.get(" ")
        if not g: continue
        if glyphs: width += 1
        glyphs.append((g, width)); width += g[0]
    if width <= 21:
        x0 = (21 - width) // 2
        cv = [["."] * 21 for _ in range(5)]
        for (w, cols), gx in glyphs:
            for c in range(w):
                if 0 <= x0 + gx + c < 21:
                    for r in range(5):
                        if cols[c] >> r & 1: cv[r][x0 + gx + c] = "#"
        return ["".join(row) for row in cv]
    out = []
    for shift in range(width + 4):
        cv = [["."] * 21 for _ in range(5)]
        pos = shift % (width + 4)
        for (w, cols), gx in glyphs:
            for copy in (0, 1):
                for c in range(w):
                    cx = gx - pos + copy * (width + 4) + c
                    if 0 <= cx < 21:
                        for r in range(5):
                            if cols[c] >> r & 1: cv[r][cx] = "#"
        out.append(["".join(row) for row in cv])
    return out

async def wait_canvas(leds, text, timeout=4.0):
    exp = expected_of(text)
    end = time.time() + timeout
    while time.time() < end:
        c = canvas_of(leds)
        if c is not None and c in exp: return True
        await asyncio.sleep(0.03)
    return False

async def wait_away_canvas(leds, text, timeout=4.0):
    exp = expected_of(text)
    end = time.time() + timeout
    while time.time() < end:
        c = canvas_of(leds)
        if c is not None and c not in exp: return True
        await asyncio.sleep(0.03)
    return False

def avdtp_cmd(ph, cid, dcid, label, sig, params=b""):
    ph.acl(dcid, bytes([(label & 15) << 4, sig]) + params)
    r = ph.chan_get(cid, 3)
    if r is None or len(r) < 2 or (r[0] & 3) != 2 or r[1] != sig: return None
    return r[2:]

def avdtp_send(ph, cid, dcid, label, sig, params=b""): ph.acl(dcid, bytes([(label & 15) << 4, sig]) + params)

def start_echo(binary, leds=None, extra=None):
    state = tempfile.mkdtemp(prefix="hm-avrcp-state-")
    with open(os.path.join(state, "config"), "w") as f: f.write("bluetooth_audio=on\n")
    with open(os.path.join(state, "api_key"), "w") as f: f.write("test\n")
    with open(os.path.join(state, "bt_keys"), "w") as f: f.write(PHONE[::-1].hex() + " 4 " + "11" * 16 + "\n")
    ph = Phone()
    log = os.path.join(state, "log")
    env = dict(os.environ, HASSMIC_LOG_TOPICS="all", HASSMIC_STATE=state, HASSMIC_CAP=f"{ROOT}/testdata/alexa_espeak.raw",
               HASSMIC_PLAY=os.path.join(state, "play.raw"), HASSMIC_MDNS_FILE=os.path.join(state, "none"),
               HASSMIC_ARB_ADDR="127.255.255.255", HASSMIC_MODELS=os.path.join(state, "models"),
               HASSMIC_ADB_OPEN=os.path.join(state, "adb-open"), HASSMIC_BT_DEV=ph.path, HASSMIC_SCO="hci",
               HASSMIC_FAKE_ADDRS=os.path.join(state, "addrs"), **(extra or {}))
    open(env["HASSMIC_FAKE_ADDRS"], "w").write("127.0.0.1\n")
    if leds:
        env.setdefault("HASSMIC_FAKE_DISPLAY", leds)
        env.setdefault("HASSMIC_LED_ROOT", leds)
    proc = subprocess.Popen([binary, "-P", "esphome", "-p", str(PORT), "-n", "Echo AVRCP", "-L", "-z", "0", "-o", "0", "-a", "0", "-W", "0"],
                            env=env, stderr=open(log, "w"))
    return proc, ph, log

def open_avctp(ph, psm=0x17):
    cid, dcid, res = ph.open_chan(psm)
    return cid, dcid, res, ph.chan_get(cid, 2)

def connect_a2dp(ph, seid, media=True):
    """Open the AVDTP signalling channel and configure/open the SBC sink endpoint (SEID as discovered)."""
    cid, dcid, res = ph.open_chan(0x19)
    if dcid is None: return None
    r = avdtp_cmd(ph, cid, dcid, 1, 1)                      # DISCOVER
    if r is None: return None
    # configure SBC: ACP SEID (Echo sink), INT SEID (phone source 1), media transport, SBC config
    cfg = bytes([0x12, 0x15, 0x02, 0x35])                   # 44.1/48 kHz, stereo, 16 blocks, 8 subbands, SNR, bitpool 2..53
    if avdtp_cmd(ph, cid, dcid, 2, 3, bytes([seid << 2, 1 << 2, 1, 0, 7, 6, 0x00, 0x00]) + cfg) is None: return None
    if avdtp_cmd(ph, cid, dcid, 3, 6, bytes([seid << 2])) is None: return None    # OPEN
    mcid = None
    if media:
        mcid, mdcid, _ = ph.open_chan(0x19)                 # media transport
    avdtp_send(ph, cid, dcid, 4, 7, bytes([seid << 2]))    # START
    r = ph.chan_get(cid, 3)
    if r is None or (r[0] & 3) != 2 or r[1] != 7: return None
    return cid, dcid, mcid

def attr(id, s):
    b = s.encode("utf-8")
    return struct.pack(">I", id) + struct.pack(">H", 106) + struct.pack(">H", len(b)) + b

async def main():
    # ---- matrix-display model: protocol exchange
    leds = tempfile.mkdtemp(prefix="hm-avrcp-leds-")
    for _n in range(3):
        _d = f"{leds}/aw21036:frame_{_n}"; os.makedirs(_d + "/device")
        for _f, _t in (("frame", ""), ("brightness", "9"), ("device/whitebalance", "1 1 1")): open(f"{_d}/{_f}", "w").write(_t + "\n")
    shutil.copyfile(f"{ROOT}/tests/unit/display_font.json", f"{leds}/LEDSegmentConfig.json")
    proc, ph, log = start_echo(f"{ROOT}/build/hassmic-host-clock", leds)
    try:
        check(wait(lambda: any(o == 0x0c1a for o, p in list(ph.cmds.queue)), 10), "controller ready")
        check(ph.connect(), "phone link accepted")
        ccid, cdcid, res, first = open_avctp(ph)
        check(cdcid is not None and first is not None, "AVCTP channel opened and metadata registration requested")
        reg = avctp_request(first)
        check(reg is not None and reg["type"] == 0 and reg["profile"] == b"\x11\x0e" and reg["code"] == 0x03 and
              reg["vendor"] == (0x00, 0x00, 0x19, 0x58) and reg["pdu"] == 0x31 and reg["plen"] == 5 and
              reg["params"] == bytes([0x02, 0, 0, 0, 0]),
              f"RegisterNotification EVENT_TRACK_CHANGED: five-byte body with playback interval ({reg['params'].hex() if reg else None})")
        reg_label = reg["label"]
        # INTERIM keeps the notification transaction alive; no new request may be sent yet
        ph.acl(cdcid, avctp_response(reg_label, 0x0f, 0x31, bytes([0x02, 0, 0, 0, 0])))
        check(ph.chan_get(ccid, 0.3) is None, "INTERIM keeps the notification without re-registering")

        # discover and configure the SBC sink endpoint; A2DP start asks for the current track's attributes
        cid, dcid, mcid = connect_a2dp(ph, 1)
        check(cid is not None, "A2DP stream started")
        got = []
        end = time.time() + 2
        while time.time() < end and len(got) < 1:
            p = ph.chan_get(ccid, 0.2)
            if p:
                r = avctp_request(p)
                if r: got.append(r)
        ga = next((r for r in got if r["pdu"] == 0x20), None)
        check(ga is not None and ga["plen"] == 17 and ga["params"] == bytes([0, 0, 0, 0, 0, 0, 0, 0, 2, 0, 0, 0, 1, 0, 0, 0, 2]),
              f"GetElementAttributes: all-zero current-track id and title/artist attributes ({ga['params'].hex() if ga else None})")
        ga_labels = [r["label"] for r in got if r["pdu"] == 0x20]
        check(reg_label not in ga_labels, "GetElementAttributes uses a free transaction label, not the notification's")
        # answer with title/artist and check the display shows it
        if ga:
            params = bytes([2]) + attr(1, "Title") + attr(2, "Artist")
            ph.acl(cdcid, avctp_response(ga["label"], 0x0c, 0x20, params))
            check(await wait_canvas(leds, "ARTIST - TITLE"), "AVRCP attributes appear on the matrix (ARTIST - TITLE)")

        # CHANGED triggers GetAttributes again and a fresh RegisterNotification, with free labels
        if ga:
            ph.acl(cdcid, avctp_response(reg_label, 0x0d, 0x31, bytes([0x02, 0, 0, 0, 0])))
            got = []
            end = time.time() + 2
            while time.time() < end and len(got) < 2:
                p = ph.chan_get(ccid, 0.2)
                if p:
                    r = avctp_request(p)
                    if r: got.append(r)
            pdus = [r["pdu"] for r in got]
            check(pdus.count(0x20) == 1 and pdus.count(0x31) == 1,
                  f"CHANGED: GetAttributes and a new RegisterNotification ({pdus})")
            check(all(r["pdu"] != 0x31 or r["params"] == bytes([0x02, 0, 0, 0, 0]) for r in got),
                  "re-registration carries the five-byte event body")
            check(len({r["label"] for r in got}) == 2 and reg_label not in {r["label"] for r in got},
                  "re-registration uses free labels and does not collide")
            ga2 = next((r for r in got if r["pdu"] == 0x20), None)
            reg2 = next((r for r in got if r["pdu"] == 0x31), None)
            if ga2:
                # malformed reply: declared length beyond the packet, carrying a bogus title; must be ignored/released
                bad_params = bytes([1]) + attr(1, "Bad")
                hdr = bytes([(ga2["label"] << 4) | 2, 0x11, 0x0e, 0x0c, 0x48, 0x00, 0x00, 0x19, 0x58, 0x20, 0x00, 0x00, 0x20])
                ph.acl(cdcid, hdr + bad_params)
                await asyncio.sleep(0.2)
                check(not any(c == expected_of("BAD")[0] for c in [canvas_of(leds)] if c is not None),
                      "malformed reply is ignored (no BAD title)")
            if reg2:
                ph.acl(cdcid, avctp_response(reg2["label"], 0x0f, 0x31, bytes([0x02, 0, 0, 0, 0])))
            # disconnect the AVCTP channel: source gone, title cleared, registration state reset; reopening asks again
            ph.sig_cmd(0x06, struct.pack("<HH", cdcid, ccid)); ph.sig_get(0x07)
            check(await wait_away_canvas(leds, "ARTIST - TITLE", 2), "disconnected source clears the stale title")
            await asyncio.sleep(0.2)
            ccid2, cdcid2, res2, again = open_avctp(ph)
            check(cdcid2 is not None and again is not None, "reopened AVCTP channel asks for metadata registration again")
            r2 = avctp_request(again)
            check(r2 is not None and r2["pdu"] == 0x31 and r2["params"] == bytes([0x02, 0, 0, 0, 0]),
                  "fresh registration after source disconnect is well formed")
    finally:
        proc.terminate(); proc.wait()

    # ---- a model without the matrix display sends no AVRCP metadata requests
    proc2, ph2, log2 = start_echo(f"{ROOT}/build/hassmic-host")
    try:
        check(wait(lambda: any(o == 0x0c1a for o, p in list(ph2.cmds.queue)), 10), "plain model: controller ready")
        check(ph2.connect(), "plain model: phone link accepted")
        ccid, cdcid, res, first = open_avctp(ph2)
        check(cdcid is not None, "plain model: AVCTP channel opened")
        got = ph2.chan_get(ccid, 1.0)
        check(got is None, "plain model: no AVRCP metadata request on a model without the matrix display")
    finally:
        proc2.terminate(); proc2.wait()
    print("FAILED" if check.failed else "all good")
    sys.exit(1 if check.failed else 0)

asyncio.run(main())
