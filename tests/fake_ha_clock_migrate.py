#!/usr/bin/env python3
"""An Echo Dot 5 with clock updating from this fork's DisplayD build to display.c (Echo Dot 5 with clock, Fire OS 8349):
the retired display_* settings in state/config carry over once to the clock_* settings that replace them, the active
fork display settings keep their values, and the new keys' values always win.  Once settings are saved the old
DisplayD keys are no longer in the file; a running clock display shows the carried-over state (build/hassmic-host-clock)."""
import asyncio, os, subprocess, tempfile
os.environ.setdefault("HASSMIC_LOG_TOPICS", "all")
from aioesphomeapi import APIClient

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PORT = 16995


def check(cond, what):
    print(("ok   " if cond else "FAIL ") + what)
    if not cond: check.failed = True
check.failed = False


async def until(cond, timeout=8.0):
    end = asyncio.get_running_loop().time() + timeout
    while not cond() and asyncio.get_running_loop().time() < end:
        await asyncio.sleep(0.02)
    return cond()


async def main():
    tmp = tempfile.mkdtemp(); state = os.path.join(tmp, "state"); leds = os.path.join(tmp, "leds"); os.makedirs(state)
    for n in range(3):
        d = f"{leds}/aw21036:frame_{n}"; os.makedirs(d + "/device")
        for f, t in (("frame", ""), ("brightness", "9"), ("device/whitebalance", "1 1 1")): open(f"{d}/{f}", "w").write(t + "\n")
    lux = os.path.join(tmp, "lux"); open(lux, "w").write("0\n")
    env = dict(os.environ, HASSMIC_FAKE_DISPLAY=leds, HASSMIC_LED_ROOT=tmp, HASSMIC_LUX=lux, HASSMIC_STATE=state, HASSMIC_CAP=f"{ROOT}/testdata/alexa_espeak.raw",
               HASSMIC_PLAY=os.path.join(tmp, "play.raw"), HASSMIC_MDNS_FILE=os.path.join(tmp, "mdns"), HASSMIC_FAKE_ADDRS=os.path.join(tmp, "addrs"),
               HASSMIC_ARB_ADDR="127.255.255.255", HASSMIC_MODELS=os.path.join(tmp, "models"), HASSMIC_TIMEZONE="Europe/Berlin")
    open(env["HASSMIC_FAKE_ADDRS"], "w").write("127.0.0.1\n"); open(os.path.join(state, "adopted"), "w").write("ha\n")
    open(env["HASSMIC_PLAY"], "wb").close()
    open(os.path.join(state, "timezone"), "w").write("Europe/Berlin\n")
    conf_path = os.path.join(state, "config")
    conf = lambda: dict(l.strip().split("=", 1) for l in open(conf_path) if "=" in l and not l.startswith("#"))
    frames = lambda: [open(f"{leds}/aw21036:frame_{n}/frame").read().split("\n")[0] for n in range(3)]
    dark = lambda: frames() == ["0" * 72] * 3
    lit = lambda: "".join(frames()).count("6f")
    logs = []

    def start():
        logs.append(os.path.join(tmp, f"log{len(logs)}"))
        return subprocess.Popen([f"{ROOT}/build/hassmic-host-clock", "-P", "esphome", "-p", str(PORT), "-n", "Echo Dot", "-W", "28931", "-a", "0", "-z", "0", "-o", "0"],
                                env=env, stderr=open(logs[-1], "w"))

    async def connect():
        for _ in range(100):
            try:
                c = APIClient("127.0.0.1", PORT, None); await c.connect(login=True); break
            except Exception: await asyncio.sleep(0.1)
        ents, services = await c.list_entities_services()
        c.now = {}; c.subscribe_states(lambda s: c.now.__setitem__(s.key, getattr(s, "state", None)))
        c.key = {e.object_id: e.key for e in ents}
        c.val = lambda n: c.now.get(c.key[n])
        return c

    # the config an Echo on the fork's DisplayD build has: display_on=off, brightness 37, auto off, 12-hour clock,
    # plus this fork's settings still active on display.c and an unrelated one
    open(conf_path, "w").write("display_on=off\ndisplay_adaptive_brightness=off\ndisplay_brightness=37\ndisplay_clock_24h=off\n"
                               "display_uppercase=off\ndisplay_assist_replies=off\ndisplay_text_timeout=17\nmic_level=-20\n")
    proc = start()
    try:
        c = await connect()
        check(await until(lambda: conf().get("clock_display") == "off" and conf().get("clock_brightness") == "37" and
                          conf().get("clock_auto_brightness") == "off" and conf().get("clock_12h") == "on"),
              f"old display_* settings carried over to clock_* ({ {k: conf().get(k) for k in ('clock_display', 'clock_brightness', 'clock_auto_brightness', 'clock_12h')} })")
        check(await until(lambda: c.val("clock_display") is False and c.val("clock_brightness") == 37 and
                          c.val("clock_auto_brightness") is False and c.val("clock_12h") is True),
              "Home Assistant sees the carried-over values")
        check(await until(dark), "the migrated clock_display=off leaves the display dark")
        k = conf()
        check(all(x not in k for x in ("display_on", "display_brightness", "display_adaptive_brightness", "display_clock_24h")) and
              k.get("display_uppercase") == "off" and k.get("display_assist_replies") == "off" and
              k.get("display_text_timeout") == "17" and k.get("mic_level") == "-20",
              "the retired DisplayD keys are gone and the active fork display settings stay in config")
        # a save from another setting keeps the active ones and does not migrate again now that the new keys are there
        cur = open(conf_path).read().replace("clock_display=off", "clock_display=on"); open(conf_path, "w").write(cur)
        c.switch_command(c.key["clock_12h"], False); await until(lambda: conf().get("clock_12h") == "off")
        k = conf()
        check(k.get("clock_12h") == "off" and k.get("display_uppercase") == "off" and
              k.get("display_text_timeout") == "17" and k.get("display_assist_replies") == "off" and
              all(x not in k for x in ("display_on", "display_brightness", "display_adaptive_brightness", "display_clock_24h")),
              "a later save keeps the active display settings and does not undo the new value")
        await c.disconnect(); proc.terminate(); proc.wait()

        # the new keys win where both are set (a config written by a newer build, or edited by hand)
        cfg = open(conf_path).read()
        for line in ("clock_display", "clock_brightness", "clock_auto_brightness", "clock_12h"):
            cfg = "\n".join(l for l in cfg.splitlines() if not l.startswith(line + "=")) + "\n"
        open(conf_path, "w").write(cfg + "clock_display=on\nclock_brightness=80\nclock_auto_brightness=on\nclock_12h=off\n"
                                   "display_on=off\ndisplay_brightness=12\ndisplay_adaptive_brightness=off\ndisplay_clock_24h=off\n")
        proc = start()
        c = await connect()
        check(await until(lambda: conf().get("clock_brightness") == "80" and conf().get("clock_auto_brightness") == "on" and
                          conf().get("clock_12h") == "off" and conf().get("clock_display") == "on"),
              "the new keys' values win over the old display_* ones")
        check(await until(lambda: lit() > 10), "the display is on again")
        await c.disconnect(); proc.terminate(); proc.wait()
    finally:
        if proc.poll() is None: proc.terminate(); proc.wait()
    print("fake_ha_clock_migrate: all passed" if not check.failed else "FAILED clock-migrate")
    raise SystemExit(1 if check.failed else 0)

asyncio.run(main())
