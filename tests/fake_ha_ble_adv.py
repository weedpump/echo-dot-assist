#!/usr/bin/env python3
"""BLE Advertising Proxy (ha-ble-adv / ESPHome ble_adv_proxy compatibility) against build/hassmic-host and the fake
HCI controller of tests/fake_improv.py (HASSMIC_BT_DEV): off by default and independent of the Bluetooth proxy; the
feature adds the text sensor ble_adv_proxy_name (= node name), the services setup_svc_v0, adv_svc and adv_svc_v1 with
ESPHome's argument names and types, and the event esphome.ble_adv.raw_adv (raw, orig).  Advertising: raw payload bytes
exactly as given (not connectable, ADV_NONCONN_IND), advertising interval at least 0xa0 (the fake controller refuses
less with HCI 0x12, as the Echo Dot 3 did), identical repeats coalesced into one continuous burst, a guaranteed minimum
on-time for short ha-ble-adv requests, queue order, automatic end, v0's three repeats at duration/3, validation of
hex/length/duration/repeat, bounded retries and a bad packet not blocking the FIFO, debug logs, and switching the
feature off stops a running advertisement and removes its entities.  Receiving: setup required, ignored MACs, ignored
16-bit IDs, prefix duplicate filtering with sliding expiry, ignored advertisements from adv_svc_v1, and the scanner
running for the feature even with the Bluetooth proxy off while its proxy stays intact."""
import asyncio, os, struct, tempfile, threading, time
from aioesphomeapi import APIClient, TextSensorInfo, TextSensorState
from esphome_common import check, until, sync, run
from fake_improv import Controller

PORTS = (17321, 17322, 17323, 17324, 17325)
OP_ADV_PARAMS, OP_ADV_DATA, OP_ADV_RSP, OP_ADV_ENABLE = 0x2006, 0x2008, 0x2009, 0x200a
OP_SCAN_ENABLE = 0x200c
ECHO = "C4:95:00:56:95:C4"
SAMPLE = "0201021b16f0081000e9e8a410e22000fa0383d2c646ef063700f0371e0eb7"      # the FanLamp-like remote in the report


def adv_name(name):
    b = name.encode()
    return bytes([2, 1, 6, len(b) + 2, 9]) + b


def adv_uuid(uuid, data=b"\x11\x22"):
    return bytes([2, 1, 6, 5, 0x16, uuid & 0xff, uuid >> 8]) + data


class AdvController(Controller):
    """The controller recording every HCI command with its time; scan enable tracked; advertisements injected.
    Like the Echo Dot 3's controller, ADV_NONCONN_IND with an advertising interval below 0xa0 units (100 ms) or above
    0x4000 is refused with Command Complete status 0x12 (Invalid HCI Command Parameters).  fail_next injects HCI
    failures (op, status, count)."""

    def __init__(self):
        self.ops, self.lock2, self.scan = [], threading.Lock(), 0
        self.bad_adv_params, self.fail_ops = 0, []
        super().__init__()

    def fail_next(self, op, status, count=1):
        with self.lock2:
            self.fail_ops.append([op, status, count])

    def command(self, op, par):
        reject = None
        with self.lock2:
            self.ops.append((time.monotonic(), op, bytes(par)))
            if op == OP_SCAN_ENABLE:
                self.scan = par[0] if par else 0
            if op == OP_ADV_PARAMS and len(par) >= 15 and par[4] == 0x03:
                lo, hi = struct.unpack("<HH", par[:4])
                if lo < 0xA0 or hi < 0xA0 or lo > 0x4000 or hi > 0x4000 or lo > hi:
                    self.bad_adv_params += 1
                    reject = 0x12
            if reject is None and self.fail_ops and self.fail_ops[0][0] == op:
                reject = self.fail_ops[0][1]
                if self.fail_ops[0][2] <= 1: self.fail_ops.pop(0)
                else: self.fail_ops[0][2] -= 1
        if reject is not None:
            self.event(0x0e, struct.pack("<BHB", 1, op, reject))
            return
        super().command(op, par)

    def mark(self):
        with self.lock2:
            return len(self.ops)

    def since(self, mark):
        with self.lock2:
            return list(self.ops[mark:])

    def advert(self, addr, data, rssi=-40):
        rep = bytes([0x02, 1, 0, 0]) + addr.to_bytes(6, "little") + bytes([len(data)]) + data + struct.pack("b", rssi)
        self.event(0x3e, rep)


def adv_ops(cmds):
    return [(t, op, p) for t, op, p in cmds if op in (OP_ADV_PARAMS, OP_ADV_DATA, OP_ADV_RSP, OP_ADV_ENABLE)]


def adv_data_seq(cmds):
    out = []
    for _, op, p in adv_ops(cmds):
        if op == OP_ADV_DATA:
            out.append(p[1:1 + p[0]])
    return out


def enable_seq(cmds):
    return [p[0] for _, op, p in adv_ops(cmds) if op == OP_ADV_ENABLE]


def adv_durations(cmds):
    out, start = [], None
    for t, op, p in adv_ops(cmds):
        if op == OP_ADV_ENABLE and p[0] == 1:
            start = t
        elif op == OP_ADV_ENABLE and p[0] == 0 and start is not None:
            out.append(t - start); start = None
    return out


def adv_params(cmds):
    return [struct.unpack("<HH", p[:4]) + (p[4],) for _, op, p in adv_ops(cmds) if op == OP_ADV_PARAMS]


def waits_off(ctl, timeout=3.0):
    return until(lambda: ctl.adv["on"] == 0, timeout)


def finished(ctl, mark, enables, timeout=4.0):
    async def wait():
        def done():
            seq = enable_seq(adv_ops(ctl.since(mark)))
            return seq.count(1) >= enables and bool(seq) and seq[-1] == 0
        return await until(done, timeout)
    return wait()


async def connect(port):
    cli = APIClient("127.0.0.1", port, None)
    await asyncio.wait_for(cli.connect(login=True), 5)
    return cli


async def reconnect(e, old):
    if old is not None:
        try: await old.disconnect()
        except Exception: pass
    await asyncio.sleep(0.15)
    for _ in range(60):
        try:
            c = await connect(e.PORT)
            await asyncio.wait_for(c.device_info(), 2)
            return c
        except Exception:
            await asyncio.sleep(0.1)
    raise RuntimeError("no reconnect")


async def setup_api(cli):
    """list entities/services, subscribe states and Home Assistant actions (as HA's esphome integration does)"""
    ents, svcs = await cli.list_entities_services()
    states, events = [], []
    cli.subscribe_home_assistant_states_and_services(
        on_state=states.append, on_service_call=events.append,
        on_state_sub=lambda *a: None, on_state_request=lambda *a: None)
    await sync(cli)
    return ents, svcs, states, events


async def inject(ctl, addr, data, events, timeout=1.5):
    n = len(events)
    ctl.advert(addr, data)
    return await until(lambda: len(events) > n, timeout)


async def main(e):
    check(await until(lambda: "bluetooth: controller ready" in e.log(), 10), "the controller came up")
    check(e.pv("ble_adv_proxy") == 0, "BLE Advertising Proxy off by default")
    cli = await connect(e.PORT)
    ents, svcs, states, events = await setup_api(cli)
    check(not any(x.object_id == "ble_adv_proxy_name" for x in ents)
          and not any(s.name in ("setup_svc_v0", "adv_svc", "adv_svc_v1") for s in svcs),
          "off: no text sensor and no ble_adv services listed")
    check(not ctl.scan, "off: the feature alone does not scan")

    # ---- on the settings page: saved, links close, entities and services appear
    r = e.page.set(ble_adv_proxy="on")
    check(r.get("applied") == 1 and e.conf().get("ble_adv_proxy") == "on", f"switched on and persisted: {r}")
    check(e.pv("bluetooth_proxy") == 1, "Bluetooth proxy untouched by the new feature")
    cli = await reconnect(e, cli)
    ents, svcs, states, events = await setup_api(cli)
    by = {x.object_id: x for x in ents}
    ts = by.get("ble_adv_proxy_name")
    check(isinstance(ts, TextSensorInfo) and ts.name == "ble_adv_proxy_name" and not ts.disabled_by_default,
          f"text sensor ble_adv_proxy_name listed (ha-ble-adv finds sensor.<device>_ble_adv_proxy_name): {ts}")
    sv = {s.name: s for s in svcs}
    expected = {
        "setup_svc_v0": [("ignored_duration", 2), ("ignored_cids", 6), ("ignored_macs", 7)],
        "adv_svc": [("raw", 3), ("duration", 2)],
        "adv_svc_v1": [("raw", 3), ("duration", 2), ("repeat", 2), ("ignored_advs", 7), ("ignored_duration", 2)],
    }
    for name, args in expected.items():
        s = sv.get(name)
        check(s is not None and [(a.name, int(a.type)) for a in s.args] == args,
              f"service {name}: arguments and ESPHome types {[(a.name, int(a.type)) for a in s.args] if s else None}")
    dev = await cli.device_info()
    check(dev.name == "echo-dot", f"device name for HA's esphome.<name>_<service> names: {dev.name!r}")
    await until(lambda: any(isinstance(x, TextSensorState) and x.key == ts.key for x in states))
    vals = [x.state for x in states if isinstance(x, TextSensorState) and x.key == ts.key]
    check(vals and vals[-1] == "echo-dot", f"ble_adv_proxy_name state is the node name: {vals}")
    check(await until(lambda: ctl.scan == 1), "Home Assistant subscribed to actions: the controller scans for events")

    # ---- receiving: setup required, events raw/orig
    ctl.advert(0x112233445566, bytes.fromhex(SAMPLE))
    await sync(cli); await asyncio.sleep(0.25)
    check(not events, "no raw_adv event before setup_svc_v0")
    await cli.execute_service(sv["setup_svc_v0"], {"ignored_duration": 1000.0, "ignored_cids": [float(0x1234)],
                                                    "ignored_macs": ["AA:BB:CC:DD:EE:FF"]})
    await sync(cli); await asyncio.sleep(0.1)
    check("BLE adv setup refused" not in e.log(), "setup_svc_v0 accepted")
    check(await inject(ctl, 0x112233445566, bytes.fromhex(SAMPLE), events), "a received advertisement fires an event")
    ev = events[-1]
    check(ev.is_event and ev.service == "esphome.ble_adv.raw_adv"
          and ev.data.get("raw") == SAMPLE and ev.data.get("orig") == "11:22:33:44:55:66",
          f"esphome.ble_adv.raw_adv with raw (hex) and orig (MAC): {ev.service} {ev.is_event} {ev.data}")

    # duplicate: same packet again within the window is filtered; after it, it comes again; prefix matches too
    n = len(events); ctl.advert(0x112233445566, bytes.fromhex(SAMPLE))
    await sync(cli); await asyncio.sleep(0.2)
    check(len(events) == n, "a duplicate within the window is filtered")
    base = adv_name("Dup1"); longer = base + bytes([3, 0x16, 0xAA, 0xBB])
    check(await inject(ctl, 0x010203040506, base, events), "a new advertisement passes")
    n = len(events); ctl.advert(0x060504030201, longer)
    await sync(cli); await asyncio.sleep(0.2)
    check(len(events) == n, "a packet whose prefix was just received is a duplicate (as the reference's rule)")
    await asyncio.sleep(1.1)
    check(await inject(ctl, 0x112233445566, bytes.fromhex(SAMPLE), events), "after the duplicate window it passes again")

    # ignored MAC, ignored 16-bit ID
    other = adv_name("Lamp2")
    n = len(events); ctl.advert(0xAABBCCDDEEFF, other)
    await sync(cli); await asyncio.sleep(0.2)
    check(len(events) == n, "an ignored MAC is filtered")
    check(await inject(ctl, 0x010203040507, other, events), "the same advertisement from another MAC passes")
    n = len(events); ctl.advert(0x010203040508, adv_uuid(0x1234))
    await sync(cli); await asyncio.sleep(0.2)
    check(len(events) == n, "an ignored 16-bit ID (first non-flag AD element, little endian) is filtered")
    check(await inject(ctl, 0x010203040508, adv_uuid(0x08F0), events), "another 16-bit ID passes")
    company = bytes([2, 1, 6, 4, 0xFF]) + struct.pack("<H", 0x1234) + b"\x01"
    n = len(events); ctl.advert(0x01020304050E, company)
    await sync(cli); await asyncio.sleep(0.2)
    check(len(events) == n, "the same ID as a company ID (AD 0xFF) is filtered too")

    # ---- advertising: coalesced repeats, non-connectable, interval >= 0xa0, exact bytes, automatic stop
    raw_a = bytes.fromhex(SAMPLE)
    mark = ctl.mark()
    await cli.execute_service(sv["adv_svc_v1"], {"raw": SAMPLE, "duration": 80.0, "repeat": 3.0,
                                                 "ignored_advs": [], "ignored_duration": 0.0})
    await sync(cli)
    check(await finished(ctl, mark, 1), "three repeats sent as one burst, then stopped")
    cmds = adv_ops(ctl.since(mark))
    check(enable_seq(cmds) == [1, 0], f"identical repeats coalesced into one enable/disable: {enable_seq(cmds)}")
    params = adv_params(cmds)
    check(len(params) == 1 and params[0] == (160, 160, 0x03),
          f"ADV_NONCONN_IND with interval clamped to 0xa0 (100 ms): {params}")
    check(adv_data_seq(ctl.since(mark)) == [raw_a], "advertising data is the raw packet byte for byte")
    ds = adv_durations(cmds)
    check(len(ds) == 1 and 0.17 <= ds[0] <= 1.0,
          f"3 x 80 ms = 240 ms continuous on-time: {ds[0] * 1000:.0f} ms")
    nops = len(ctl.since(mark)); await asyncio.sleep(0.2)
    check(not [op for _, op, _ in ctl.since(mark)[nops:] if op in (OP_ADV_DATA, OP_ADV_ENABLE)],
          "nothing left advertising after the burst ended")
    check(ctl.bad_adv_params == 0, "no invalid ADV_NONCONN_IND parameters reached the controller")

    # short ha-ble-adv request (duration 20 ms, repeat 3): interval 0xa0, on-time extended past interval + jitter
    mark = ctl.mark()
    await cli.execute_service(sv["adv_svc_v1"], {"raw": raw_a.hex(), "duration": 20.0, "repeat": 3.0,
                                                 "ignored_advs": [], "ignored_duration": 0.0})
    await sync(cli)
    check(await finished(ctl, mark, 1), "short request advertised")
    cmds = adv_ops(ctl.since(mark))
    check(enable_seq(cmds) == [1, 0] and adv_params(cmds) == [(160, 160, 0x03)]
          and adv_data_seq(ctl.since(mark)) == [raw_a],
          f"short duration 20 ms: interval 0xa0, one burst: {adv_params(cmds)}")
    ds = adv_durations(cmds)
    check(len(ds) == 1 and 0.14 <= ds[0] <= 0.6,
          f"short burst lasts at least interval + 50 ms margin (150 ms): {ds[0] * 1000:.0f} ms")
    check(await until(lambda: "raw advertising start:" in e.log() and "on for 150 ms" in e.log(), 2),
          "debug log names interval and effective on-time")

    # queue order: two bursts A then B; identical split service calls merge into one continuous burst
    adv_a, adv_b = raw_a, adv_name("Queued")
    mark = ctl.mark()
    await cli.execute_service(sv["adv_svc_v1"], {"raw": adv_a.hex(), "duration": 60.0, "repeat": 2.0,
                                                 "ignored_advs": [], "ignored_duration": 0.0})
    await cli.execute_service(sv["adv_svc_v1"], {"raw": adv_b.hex(), "duration": 60.0, "repeat": 1.0,
                                                 "ignored_advs": [], "ignored_duration": 0.0})
    await sync(cli)
    check(await finished(ctl, mark, 2), "queued calls advertised one after the other")
    check(adv_data_seq(ctl.since(mark)) == [adv_a, adv_b],
          f"queue order A then B: {[x.hex()[:12] for x in adv_data_seq(ctl.since(mark))]}")
    check(adv_params(ctl.since(mark)) == [(160, 160, 0x03)] * 2, "both short bursts clamped to interval 0xa0")
    split = adv_name("Split")
    mark = ctl.mark()
    await cli.execute_service(sv["adv_svc_v1"], {"raw": split.hex(), "duration": 100.0, "repeat": 2.0,
                                                 "ignored_advs": [], "ignored_duration": 0.0})
    await sync(cli)
    check(await until(lambda: ctl.adv["on"] == 1, 1), "first split burst started")
    await cli.execute_service(sv["adv_svc_v1"], {"raw": split.hex(), "duration": 100.0, "repeat": 3.0,
                                                 "ignored_advs": [], "ignored_duration": 0.0})
    await sync(cli)
    check(await finished(ctl, mark, 1), "second identical call merged while the burst played")
    cmds = adv_ops(ctl.since(mark)); ds = adv_durations(cmds)
    check(enable_seq(cmds) == [1, 0] and adv_data_seq(ctl.since(mark)) == [split]
          and adv_params(cmds) == [(160, 160, 0x03)] and len(ds) == 1 and 0.35 <= ds[0] <= 1.3,
          f"identical split calls became one burst (~500 ms): {ds[0] * 1000:.0f} ms, enables {enable_seq(cmds)}")

    # v0: three repeats of duration/3 coalesced, and the sent packet suppressed as a duplicate
    mark = ctl.mark()
    await cli.execute_service(sv["adv_svc"], {"raw": adv_b.hex(), "duration": 120.0})
    await sync(cli)
    check(await finished(ctl, mark, 1), "adv_svc: one coalesced burst")
    cmds = adv_ops(ctl.since(mark))
    check(enable_seq(cmds) == [1, 0] and adv_data_seq(ctl.since(mark)) == [adv_b]
          and adv_params(cmds) == [(160, 160, 0x03)],
          "adv_svc: 3 x 40 ms coalesced, interval clamped to 0xa0")
    n = len(events)
    ctl.advert(0x010203040509, adv_b)
    await sync(cli); await asyncio.sleep(0.2)
    check(len(events) == n, "adv_svc suppresses its own packet for the setup duplicate window")
    await asyncio.sleep(1.1)
    check(await inject(ctl, 0x010203040509, adv_b, events), "after the window it is received again")

    # ignored_advs from adv_svc_v1 with its own ign_duration (250 ms); a duplicate hit slides the window to the
    # setup duplicate duration (1000 ms), as the reference's check_add_dupe_packet does
    sup = adv_name("SelfEcho")
    mark = ctl.mark()
    await cli.execute_service(sv["adv_svc_v1"], {"raw": adv_b.hex(), "duration": 40.0, "repeat": 1.0,
                                                 "ignored_advs": [sup.hex()], "ignored_duration": 250.0})
    await sync(cli)
    await until(lambda: ctl.adv["on"] == 1, 1)
    n = len(events); ctl.advert(0x01020304050A, sup)
    await sync(cli); await asyncio.sleep(0.15)
    check(len(events) == n, "ignored_advs suppresses that advertisement")
    await finished(ctl, mark, 1); await asyncio.sleep(1.1)
    check(await inject(ctl, 0x01020304050A, sup, events), "after the duplicate window refreshed by the echo, it passes")

    # validation: bad hex, length, duration, repeat: refused, nothing advertised, controller keeps working
    mark = ctl.mark()
    bad_calls = [
        {"raw": "zz", "duration": 40.0, "repeat": 1.0, "ignored_advs": [], "ignored_duration": 0.0},
        {"raw": "abc", "duration": 40.0, "repeat": 1.0, "ignored_advs": [], "ignored_duration": 0.0},
        {"raw": "02" * 32, "duration": 40.0, "repeat": 1.0, "ignored_advs": [], "ignored_duration": 0.0},
        {"raw": adv_b.hex(), "duration": 0.0, "repeat": 1.0, "ignored_advs": [], "ignored_duration": 0.0},
        {"raw": adv_b.hex(), "duration": 70000.0, "repeat": 1.0, "ignored_advs": [], "ignored_duration": 0.0},
        {"raw": adv_b.hex(), "duration": 40.0, "repeat": 0.0, "ignored_advs": [], "ignored_duration": 0.0},
        {"raw": adv_b.hex(), "duration": 40.0, "repeat": 300.0, "ignored_advs": [], "ignored_duration": 0.0},
    ]
    for c in bad_calls:
        await cli.execute_service(sv["adv_svc_v1"], c)
    await sync(cli); await asyncio.sleep(0.25)
    check(not [op for _, op, _ in ctl.since(mark) if op in (OP_ADV_DATA, OP_ADV_ENABLE)],
          "invalid hex/length/duration/repeat refused: no HCI advertising command")
    check(await inject(ctl, 0x01020304050B, adv_name("AfterBad"), events), "events keep working after refused calls")
    mark = ctl.mark()
    await cli.execute_service(sv["adv_svc"], {"raw": adv_name("Good").hex(), "duration": 30.0})
    await sync(cli)
    check(await finished(ctl, mark, 1) and adv_data_seq(ctl.since(mark)) == [adv_name("Good")],
          "a valid adv_svc after refused calls still works")

    # malformed service arguments (missing/wrong types) are refused without touching the controller
    mark = ctl.mark()
    try:
        await cli.execute_service(sv["adv_svc"], {"raw": 123, "duration": 40.0})
    except Exception:
        pass
    await sync(cli); await asyncio.sleep(0.15)
    check(not [op for _, op, _ in ctl.since(mark) if op in (OP_ADV_DATA, OP_ADV_ENABLE)],
          "malformed service arguments refused")

    # ---- HCI failures: permanent 0x12 drops the packet at once, the next queued one still plays
    perm, nxt = adv_name("PermFail"), adv_name("AfterPerm")
    mark = ctl.mark()
    ctl.fail_next(OP_ADV_PARAMS, 0x12, 1)
    await cli.execute_service(sv["adv_svc_v1"], {"raw": perm.hex(), "duration": 60.0, "repeat": 1.0,
                                                 "ignored_advs": [], "ignored_duration": 0.0})
    await cli.execute_service(sv["adv_svc_v1"], {"raw": nxt.hex(), "duration": 60.0, "repeat": 1.0,
                                                 "ignored_advs": [], "ignored_duration": 0.0})
    await sync(cli)
    t0 = time.monotonic()
    check(await finished(ctl, mark, 1, timeout=1.5) and adv_data_seq(ctl.since(mark)) == [nxt],
          f"permanent HCI 0x12 dropped the first packet, the next was advertised: {[x.hex()[:12] for x in adv_data_seq(ctl.since(mark))]}")
    check(time.monotonic() - t0 < 1.0, "a permanent HCI failure does not block the queue")
    check(await until(lambda: "command 2006, HCI status 0x12, attempt 1/3 (permanent, packet dropped)" in e.log(), 2),
          "HCI failure logged with command, status and attempt")

    # temporary failure: retried up to 3 times with 100 ms delay, succeeds on the third attempt
    retry = adv_name("Retry")
    mark = ctl.mark()
    ctl.fail_next(OP_ADV_ENABLE, 0x0c, 2)
    t0 = time.monotonic()
    await cli.execute_service(sv["adv_svc_v1"], {"raw": retry.hex(), "duration": 20.0, "repeat": 1.0,
                                                 "ignored_advs": [], "ignored_duration": 0.0})
    await sync(cli)
    check(await finished(ctl, mark, 1, timeout=2.0) and enable_seq(ctl.since(mark)) == [1, 1, 1, 0]
          and adv_data_seq(ctl.since(mark)) == [retry] * 3,
          f"two temporary HCI failures retried, third attempt worked: enables {enable_seq(ctl.since(mark))}")
    check(0.18 <= time.monotonic() - t0 <= 1.3, "temporary retries waited 100 ms each, not 5 s")
    check(await until(lambda: "attempt 1/3 (temporary, retrying in 100 ms)" in e.log()
                      and "attempt 2/3 (temporary, retrying in 100 ms)" in e.log(), 2),
          "temporary HCI failures logged with attempt and retry delay")

    # three temporary failures drop the packet; the next queued one still plays
    exhausted, after = adv_name("Exhaust"), adv_name("AfterTemp")
    mark = ctl.mark()
    ctl.fail_next(OP_ADV_ENABLE, 0x0c, 3)
    t0 = time.monotonic()
    await cli.execute_service(sv["adv_svc_v1"], {"raw": exhausted.hex(), "duration": 20.0, "repeat": 1.0,
                                                 "ignored_advs": [], "ignored_duration": 0.0})
    await cli.execute_service(sv["adv_svc_v1"], {"raw": after.hex(), "duration": 20.0, "repeat": 1.0,
                                                 "ignored_advs": [], "ignored_duration": 0.0})
    await sync(cli)
    check(await finished(ctl, mark, 1, timeout=2.5) and adv_data_seq(ctl.since(mark))[-1] == after
          and enable_seq(ctl.since(mark))[-2:] == [1, 0],
          f"three temporary failures dropped the packet, queue went on: enables {enable_seq(ctl.since(mark))}")
    check(time.monotonic() - t0 <= 1.5, "exhausted retries do not block the FIFO")
    check(await until(lambda: "command 200a, HCI status 0x0c, attempt 3/3 (retries exhausted, packet dropped)" in e.log(), 2),
          "exhausted retries logged")
    check(ctl.bad_adv_params == 0, "the controller never received an invalid ADV_NONCONN_IND interval")

    # ---- coexistence: Bluetooth proxy still scans and forwards advertisements while raw advertising runs
    prox = []
    cli.subscribe_bluetooth_le_raw_advertisements(lambda r: prox.extend(a.address for a in r.advertisements))
    await sync(cli)
    mark = ctl.mark()
    await cli.execute_service(sv["adv_svc_v1"], {"raw": adv_a.hex(), "duration": 300.0, "repeat": 1.0,
                                                 "ignored_advs": [], "ignored_duration": 0.0})
    await sync(cli)
    await until(lambda: ctl.adv["on"] == 1, 1)
    ctl.advert(0x01020304050C, adv_name("ProxyTag"))
    check(await until(lambda: 0x01020304050C in prox, 2), "the Bluetooth proxy still receives advertisements while sending")
    check(ctl.scan == 1, "scanning stays on alongside raw advertising")
    await waits_off(ctl, 3)

    # ---- independence: Bluetooth proxy off, BLE Advertising Proxy stays and still scans/receives
    e.page.set(bluetooth_proxy="off")
    cli = await reconnect(e, cli)
    info = await cli.device_info()
    check(info.bluetooth_proxy_feature_flags == 0 and not info.bluetooth_mac_address, "Bluetooth proxy off: no proxy in device info")
    ents, svcs, states, events = await setup_api(cli)
    sv = {s.name: s for s in svcs}
    check(any(x.object_id == "ble_adv_proxy_name" for x in ents) and all(n in sv for n in expected),
          "Bluetooth proxy off: BLE adv entities and services stay")
    check(await until(lambda: ctl.scan == 1), "Bluetooth proxy off: the feature still scans for received advertisements")
    check(await inject(ctl, 0x01020304050D, adv_name("NoProxy"), events),
          "Bluetooth proxy off: raw_adv events still arrive")
    mark = ctl.mark()
    await cli.execute_service(sv["adv_svc_v1"], {"raw": adv_name("SendNoProxy").hex(), "duration": 30.0, "repeat": 1.0,
                                                 "ignored_advs": [], "ignored_duration": 0.0})
    await sync(cli)
    check(await finished(ctl, mark, 1) and adv_data_seq(ctl.since(mark)) == [adv_name("SendNoProxy")],
          "Bluetooth proxy off: raw advertising still works")

    # export carries the exported feature switches
    st, _, text = e.page.call("GET", "/api/export")
    check(st == 200 and "\nble_adv_proxy=on\n" in text.decode() and "\nbluetooth_proxy=off\n" in text.decode(),
          "export has both feature switches")

    # ---- off: a running advertisement stops early, the queued one behind it is cleared, entities removed
    mark = ctl.mark()
    queued_off = adv_name("QueuedOff")
    await cli.execute_service(sv["adv_svc_v1"], {"raw": adv_name("Long").hex(), "duration": 5000.0, "repeat": 1.0,
                                                 "ignored_advs": [], "ignored_duration": 0.0})
    await cli.execute_service(sv["adv_svc_v1"], {"raw": queued_off.hex(), "duration": 30.0, "repeat": 1.0,
                                                 "ignored_advs": [], "ignored_duration": 0.0})
    await sync(cli)
    check(await until(lambda: ctl.adv["on"] == 1, 1), "a long advertisement started")
    t0 = time.monotonic()
    r = e.page.set(ble_adv_proxy="off")
    check(r.get("applied") == 1 and e.conf().get("ble_adv_proxy") == "off", f"switched off on the page: {r}")
    check(await until(lambda: ctl.adv["on"] == 0, 1.0), "switching the feature off stops the running advertisement")
    check(time.monotonic() - t0 < 1.5, "it stopped early, not after its 5 s")
    await asyncio.sleep(0.4)
    check(queued_off not in adv_data_seq(ctl.since(mark)), "the advertisement queued behind it is cleared, not sent")
    cli = await reconnect(e, cli)
    ents, svcs, states, events = await setup_api(cli)
    check(not any(x.object_id == "ble_adv_proxy_name" for x in ents)
          and not any(s.name in ("setup_svc_v0", "adv_svc", "adv_svc_v1") for s in svcs),
          "off again: entities and services removed")
    check(not ctl.scan, "off again and proxy off: the controller stops scanning")
    await cli.disconnect()


mac = tempfile.mktemp()                         # idme's bt_mac: what read_bdaddr takes the address from
open(mac, "w").write(ECHO.replace(":", "").lower() + "\n")
ctl = AdvController()
# Improv does not advertise during the test (OOBE 600 s), so the advertiser belongs to the raw proxy.
run(main, PORTS, {"HASSMIC_BT_DEV": ctl.path, "HASSMIC_BT_MAC": mac, "HASSMIC_IMPROV_TIMES": "600 600 4 2"}, log=True)
