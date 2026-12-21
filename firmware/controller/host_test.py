#!/usr/bin/env python3
"""Host-side reader / command tool for the Traxxas TQi STM8 UART3 controller firmware (v2.5).

Usage:
  python3 host_test.py --selftest                                    # offline packet tests
  python3 host_test.py /dev/ttyUSB0                                  # stream (1 Hz HB on)
  python3 host_test.py /dev/ttyUSB0 --no-hb                          # stream WITHOUT HB (Red fault blink!)
  python3 host_test.py /dev/ttyUSB0 led 0 25 0 0                     # Green solid @ 25%
  python3 host_test.py /dev/ttyUSB0 led 1 80 150 350                 # Red blink 150/350 ms @ 80%
  python3 host_test.py /dev/ttyUSB0 cyrf 0                           # disable CYRF6936 (PD2 HIGH)
  python3 host_test.py /dev/ttyUSB0 mode 1 0 80                      # rf_mode(0..3) rx_num(0..15) telem_div
  python3 host_test.py /dev/ttyUSB0 mix 0 0 1 100 0 0 0 0            # idx ch src weight offset expo op gate
  python3 host_test.py /dev/ttyUSB0 clear-mixes                      # clear STM8 mix table
  python3 host_test.py /dev/ttyUSB0 ext 0 0 0 0 0 0                  # 6 x int16 MPU hook values
  python3 host_test.py /dev/ttyUSB0 bind 1                           # 1=start bind, 0=cancel
  python3 host_test.py /dev/ttyUSB0 cal 40 469 1006 39 549 751 950 55 40 512 1023 40 558 1023 8 8 6 6
  python3 host_test.py /dev/ttyUSB0 status                           # query MSG_STATUS
  python3 host_test.py /dev/ttyUSB0 info                             # query FW version, OPTBL, UID
  python3 host_test.py /dev/ttyUSB0 boot                             # kick STM8 into UART3 ROM bootloader
"""
import argparse
import struct
import sys
import time

SYNC1, SYNC2 = 0xAA, 0x55
MSG_TELEM = 0x01
MSG_STATUS = 0x02
CMD_SET_LED = 0x10
CMD_SET_CYRF = 0x11
CMD_GET_INFO = 0x12
CMD_GET_STATUS = 0x13
CMD_HEARTBEAT = 0x14
CMD_SET_MODE = 0x15
CMD_SET_MIX = 0x16
CMD_CLEAR_MIXES = 0x17
CMD_SET_EXT_IN = 0x18
CMD_BIND = 0x19
CMD_SET_CAL = 0x1A
CMD_ENTER_BOOT = 0x1F
MSG_ACK = 0x80
MSG_INFO = 0x81

MODE_NAMES = ["SCAN_ONLY", "TRX_TQ2", "TRX_TQ1", "TRX_TQI_EXP"]


def crc8(data: bytes) -> int:
    c = 0
    for b in data:
        c ^= b
        for _ in range(8):
            c = ((c << 1) ^ 0x07) & 0xFF if (c & 0x80) else (c << 1) & 0xFF
    return c


def pack_frame(msg_id: int, payload: bytes = b"") -> bytes:
    hdr = bytes([msg_id, len(payload)]) + payload
    return bytes([SYNC1, SYNC2]) + hdr + bytes([crc8(hdr)])


def build_command_frame(cmd: str, args: list[str]) -> tuple[bytes, bool]:
    """Return (frame_bytes, expects_ack)."""
    if cmd == "led":
        lid, duty, on_ms, off_ms = (int(x) for x in args[:4])
        return pack_frame(CMD_SET_LED, struct.pack("<BBHH", lid, duty, on_ms, off_ms)), True
    if cmd == "cyrf":
        return pack_frame(CMD_SET_CYRF, bytes([int(args[0])])), True
    if cmd == "mode":
        rf_mode, rx_num, telem_div = (int(x) for x in args[:3])
        return pack_frame(CMD_SET_MODE, struct.pack("<BBB", rf_mode, rx_num, telem_div)), True
    if cmd == "mix":
        idx, ch, src, weight, offset, expo, op, gate = (int(x) for x in args[:8])
        return pack_frame(CMD_SET_MIX, struct.pack("<BBBbbbBB", idx, ch, src, weight, offset, expo, op, gate)), True
    if cmd == "clear-mixes":
        return pack_frame(CMD_CLEAR_MIXES), True
    if cmd == "ext":
        vals = [int(x) for x in args[:6]]
        return pack_frame(CMD_SET_EXT_IN, struct.pack("<6h", *vals)), False
    if cmd == "bind":
        return pack_frame(CMD_BIND, bytes([1 if int(args[0]) else 0])), True
    if cmd == "cal":
        if len(args) == 14:
            vals = [int(x) for x in args] + [8, 8, 6, 6]
        else:
            vals = [int(x) for x in args[:18]]
        return pack_frame(CMD_SET_CAL, struct.pack("<14H4B", *vals)), True
    if cmd == "status":
        return pack_frame(CMD_GET_STATUS), False
    if cmd == "info":
        return pack_frame(CMD_GET_INFO), False
    if cmd == "boot":
        return pack_frame(CMD_ENTER_BOOT, bytes([0xB0, 0x07, 0x5A, 0xA5])), True
    raise ValueError(f"Unsupported command: {cmd}")


def unpack_telem(p: bytes):
    seq, st_l, th_l, tr_l, fn_l, msbs, btns = p
    st = st_l | ((msbs & 0x03) << 8)
    th = th_l | (((msbs >> 2) & 0x03) << 8)
    tr = tr_l | (((msbs >> 4) & 0x03) << 8)
    fn = fn_l | (((msbs >> 6) & 0x03) << 8)
    rock = btns & 1
    menu = (btns >> 1) & 1
    setb = (btns >> 2) & 1
    link = (btns >> 3) & 1
    return seq, st, th, tr, fn, rock, menu, setb, link


def read_frame(ser):
    while True:
        b = ser.read(1)
        if not b:
            return None
        if b[0] != SYNC1:
            continue
        b2 = ser.read(1)
        if not b2 or b2[0] != SYNC2:
            continue
        hdr = ser.read(2)
        if len(hdr) != 2:
            return None
        msg_id, length = hdr[0], hdr[1]
        payload = ser.read(length)
        rx_crc = ser.read(1)
        if len(payload) != length or len(rx_crc) != 1:
            return None
        if crc8(hdr + payload) == rx_crc[0]:
            return msg_id, payload


def run_selftest() -> None:
    checks = [
        ("led", ["0", "25", "0", "0"], CMD_SET_LED, 6),
        ("cyrf", ["1"], CMD_SET_CYRF, 1),
        ("mode", ["1", "0", "80"], CMD_SET_MODE, 3),
        ("mix", ["0", "0", "1", "-100", "5", "20", "0", "0"], CMD_SET_MIX, 8),
        ("clear-mixes", [], CMD_CLEAR_MIXES, 0),
        ("ext", ["100", "-200", "0", "10", "-10", "500"], CMD_SET_EXT_IN, 12),
        ("bind", ["1"], CMD_BIND, 1),
        ("cal", ["40", "469", "1006", "39", "549", "751", "950", "55",
                 "40", "512", "1023", "40", "558", "1023", "8", "8", "6", "6"], CMD_SET_CAL, 32),
        ("status", [], CMD_GET_STATUS, 0),
        ("info", [], CMD_GET_INFO, 0),
        ("boot", [], CMD_ENTER_BOOT, 4),
    ]
    for cmd, args, exp_id, exp_len in checks:
        f, _ = build_command_frame(cmd, args)
        assert f[0:2] == bytes([SYNC1, SYNC2]), cmd
        assert f[2] == exp_id, cmd
        assert f[3] == exp_len, cmd
        assert len(f) == exp_len + 5, cmd
        assert crc8(f[2:-1]) == f[-1], cmd

    # Verify Option-B telemetry round-trip
    st, th, tr, fn = 469, 751, 512, 1023
    msbs = ((st >> 8) & 3) | (((th >> 8) & 3) << 2) | (((tr >> 8) & 3) << 4) | (((fn >> 8) & 3) << 6)
    p = bytes([42, st & 0xFF, th & 0xFF, tr & 0xFF, fn & 0xFF, msbs, 0x0B])
    seq, dst, dth, dtr, dfn, rock, menu, setb, link = unpack_telem(p)
    assert (seq, dst, dth, dtr, dfn, rock, menu, setb, link) == (42, st, th, tr, fn, 1, 1, 0, 1)
    print(f"host_test selftest OK: {len(checks)} commands + Option-B telemetry verified.")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("port", nargs="?")
    ap.add_argument("cmd", nargs="?", default="stream",
                    choices=["stream", "led", "cyrf", "mode", "mix", "clear-mixes",
                             "ext", "bind", "cal", "status", "info", "boot"])
    ap.add_argument("args", nargs="*")
    ap.add_argument("--baud", type=int, default=1000000)
    ap.add_argument("--no-hb", action="store_true", help="Do not send 1 Hz heartbeat in stream mode")
    ap.add_argument("--selftest", action="store_true", help="Run offline packet verification without serial")
    ns = ap.parse_args()

    if ns.selftest:
        run_selftest()
        return
    if not ns.port:
        ap.error("port is required unless --selftest is given")

    import serial  # imported lazily so --selftest works without pyserial
    ser = serial.Serial(ns.port, ns.baud, timeout=0.5)

    expects_ack = False
    if ns.cmd != "stream":
        frame, expects_ack = build_command_frame(ns.cmd, ns.args)
        ser.write(frame)
        if ns.cmd == "ext":
            print("Sent CMD_SET_EXT_IN (no ACK expected).")
            return

    count = 0
    drops = 0
    last_seq = None
    t0 = time.monotonic()
    last_hb = 0.0
    hz = 0.0
    last_status = ""

    while True:
        now = time.monotonic()
        if ns.cmd == "stream" and not ns.no_hb and (now - last_hb >= 1.0):
            ser.write(pack_frame(CMD_HEARTBEAT))
            last_hb = now

        pkt = read_frame(ser)
        if not pkt:
            continue
        msg_id, p = pkt
        if msg_id == MSG_TELEM and len(p) == 7:
            seq, st, th, tr, fn, rock, menu, setb, link = unpack_telem(p)
            if last_seq is not None:
                expected = (last_seq + 1) & 0xFF
                if seq != expected:
                    drops += (seq - expected) & 0xFF
            last_seq = seq
            count += 1
            now = time.monotonic()
            if now - t0 >= 0.5:
                hz = count / (now - t0)
                count = 0
                t0 = now
            if ns.cmd == "stream":
                print(
                    f"{hz:7.1f} Hz drops={drops:3d} seq={seq:3d} "
                    f"ST={st:4d} TH={th:4d} TR={tr:4d} FN={fn:4d} "
                    f"SW={rock} MN={menu} SET={setb} HB={link}  {last_status}",
                    end="\r", flush=True,
                )
        elif msg_id == MSG_STATUS and len(p) == 13:
            maj, mn, flags, gd, gon, goff, rd, ron, roff = struct.unpack("<BBBBHHBHH", p)
            last_status = (
                f"[CYRF={flags&1} HB={(flags>>1)&1} BIND={(flags>>5)&1} "
                f"SPI={(flags>>6)&1} G={gd}%({gon}/{goff}) R={rd}%({ron}/{roff})]"
            )
            if ns.cmd == "status":
                print(f"\nSTATUS fw={maj}.{mn} flags=0x{flags:02X} {last_status}")
                break
        elif msg_id == MSG_ACK and len(p) == 2:
            print(f"\nACK cmd=0x{p[0]:02X} status=0x{p[1]:02X}")
            if ns.cmd == "boot" and p[1] == 0x00:
                print("STM8 resetting into UART3 ROM bootloader (1 s window, send 0x7F at 8E1, echo mode).")
            if expects_ack:
                break
        elif msg_id == MSG_INFO and len(p) == 16:
            maj, mn, optbl, rst_sr = p[0], p[1], p[2], p[3]
            uid = " ".join(f"{x:02X}" for x in p[4:16])
            print(f"\nINFO fw={maj}.{mn} optbl={optbl} rst_sr=0x{rst_sr:02X} uid={uid}")
            break


if __name__ == "__main__":
    main()
