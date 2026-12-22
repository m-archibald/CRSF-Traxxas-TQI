#!/usr/bin/env python3
"""
Interactive PC simulator for the Traxxas TQi EdgeTX-inspired OLED UI.
Compiles firmware/esp32_c3/src/oled_ui.cpp directly into liboled_ui.so via g++
and serves a live pixel-accurate HTML5 canvas UI at http://127.0.0.1:8788/.
"""
import ctypes
import json
import os
import subprocess
import sys
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.abspath(os.path.join(HERE, "..", ".."))
SRC_CPP = os.path.join(REPO, "firmware", "esp32_c3", "src", "oled_ui.cpp")
SRC_H = os.path.join(REPO, "firmware", "esp32_c3", "src", "oled_ui.h")
SO_PATH = os.path.join(HERE, "liboled_ui.so")
HTML_PATH = os.path.join(HERE, "index.html")


class OledModelSummary(ctypes.Structure):
    _fields_ = [
        ("used", ctypes.c_uint8),
        ("module_type", ctypes.c_uint8),
        ("rf_subproto", ctypes.c_uint8),
        ("name", ctypes.c_char * 20),
    ]


class OledState(ctypes.Structure):
    _fields_ = [
        ("now_ms", ctypes.c_uint32),
        ("height", ctypes.c_uint8),
        ("active_model", ctypes.c_uint8),
        ("models", OledModelSummary * 8),
        ("src_st", ctypes.c_int16),
        ("src_th", ctypes.c_int16),
        ("src_tr", ctypes.c_int16),
        ("src_fn", ctypes.c_int16),
        ("btn_rocker", ctypes.c_uint8),
        ("btn_menu", ctypes.c_uint8),
        ("btn_set", ctypes.c_uint8),
        ("ch_us", ctypes.c_int16 * 8),
        ("max_ch", ctypes.c_uint8),
        ("thr_mode", ctypes.c_uint8),
        ("thr_safe", ctypes.c_uint8),
        ("fresh", ctypes.c_uint8),
        ("stm_hb", ctypes.c_uint8),
        ("telem_hz", ctypes.c_uint16),
        ("bat_mv", ctypes.c_uint16),
        ("bat_pct", ctypes.c_uint8),
        ("bat_usb", ctypes.c_uint8),
        ("bat_warn", ctypes.c_uint8),
        ("bat_crit", ctypes.c_uint8),
        ("cyrf_ok", ctypes.c_uint8),
        ("cyrf_binding", ctypes.c_uint8),
        ("crsf_active", ctypes.c_uint8),
        ("crsf_link", ctypes.c_uint8),
        ("crsf_lq", ctypes.c_uint8),
        ("crsf_rssi", ctypes.c_uint8),
        ("crsf_snr", ctypes.c_int8),
        ("crsf_dl_lq", ctypes.c_uint8),
        ("crsf_pwr_mw", ctypes.c_uint16),
        ("crsf_baud", ctypes.c_uint32),
        ("crsf_rate_hz", ctypes.c_uint16),
        ("crsf_locked", ctypes.c_uint8),
        ("crsf_sup", ctypes.c_uint8),
        ("crsf_tx", ctypes.c_uint32),
        ("vbatt_valid", ctypes.c_uint8),
        ("vbatt_dv", ctypes.c_uint16),
        ("vbatt_da", ctypes.c_uint16),
        ("vbatt_mah", ctypes.c_uint32),
        ("vbatt_pct", ctypes.c_uint8),
        ("gps_valid", ctypes.c_uint8),
        ("gps_lat_e7", ctypes.c_int32),
        ("gps_lon_e7", ctypes.c_int32),
        ("gps_spd_dkmh", ctypes.c_uint16),
        ("gps_hdg_cdeg", ctypes.c_uint16),
        ("gps_alt_m", ctypes.c_int16),
        ("gps_sats", ctypes.c_uint8),
        ("att_valid", ctypes.c_uint8),
        ("att_pitch_ddeg", ctypes.c_int16),
        ("att_roll_ddeg", ctypes.c_int16),
        ("att_yaw_ddeg", ctypes.c_int16),
        ("fm_valid", ctypes.c_uint8),
        ("flight_mode", ctypes.c_char * 16),
        ("vario_valid", ctypes.c_uint8),
        ("vario_cms", ctypes.c_int16),
        ("baro_alt_valid", ctypes.c_uint8),
        ("baro_alt_dm", ctypes.c_int16),
        ("wifi_sta", ctypes.c_uint8),
        ("wifi_rssi", ctypes.c_int8),
        ("wifi_ip", ctypes.c_char * 16),
        ("arm_blocked", ctypes.c_uint8),
    ]


def build_lib():
    needs = (not os.path.exists(SO_PATH)) or (
        max(os.path.getmtime(SRC_CPP), os.path.getmtime(SRC_H)) > os.path.getmtime(SO_PATH)
    )
    if needs:
        cmd = [
            "g++", "-shared", "-fPIC", "-O2", "-std=c++17",
            "-DOLED_UI_HOST_SIM",
            "-I", os.path.dirname(SRC_CPP),
            SRC_CPP, "-o", SO_PATH,
        ]
        subprocess.check_call(cmd)
        print("Built:", SO_PATH)


def est_2s_pct(mv: int) -> int:
    if mv >= 8400: return 100
    if mv <= 6400: return 0
    curve = [(6400, 0), (6800, 10), (7100, 25), (7400, 50), (7650, 70), (7950, 85), (8400, 100)]
    for i in range(1, len(curve)):
        m0, p0 = curve[i - 1]
        m1, p1 = curve[i]
        if mv <= m1:
            return int(p0 + ((mv - m0) * (p1 - p0)) / (m1 - m0))
    return 100


build_lib()
LIB = ctypes.CDLL(SO_PATH)
LIB.sim_reset.restype = None
LIB.sim_set_screen.argtypes = [ctypes.c_uint8]
LIB.sim_set_telem_page.argtypes = [ctypes.c_uint8]
LIB.sim_update.argtypes = [
    ctypes.POINTER(OledState),
    ctypes.POINTER(ctypes.c_uint8),
    ctypes.POINTER(ctypes.c_int),
    ctypes.POINTER(ctypes.c_int),
    ctypes.POINTER(ctypes.c_int),
    ctypes.POINTER(ctypes.c_int),
    ctypes.POINTER(ctypes.c_int),
    ctypes.POINTER(ctypes.c_int),
]
LIB.sim_update.restype = ctypes.c_int
LIB.sim_reset()

T0 = time.monotonic()
MODELS = [
    (1, 1, 0, b"Traxxas TQ2"),
    (1, 2, 0, b"ELRS RC Car"),
    (1, 2, 0, b"ELRS Quad"),
    (0, 0, 0, b""),
    (0, 0, 0, b""),
    (0, 0, 0, b""),
    (0, 0, 0, b""),
    (0, 0, 0, b""),
]


def render_frame(req: dict) -> dict:
    st = OledState()
    st.now_ms = int((time.monotonic() - T0) * 1000) & 0xFFFFFFFF
    st.height = 64 if int(req.get("height", 32)) >= 64 else 32
    st.active_model = max(0, min(7, int(req.get("active_model", 0))))
    for i, (used, mod, sub, nm) in enumerate(MODELS):
        st.models[i].used = used
        st.models[i].module_type = mod
        st.models[i].rf_subproto = sub
        st.models[i].name = nm

    # Override active model module live if toggled in UI
    if "mod" in req:
        m_idx = st.active_model
        st.models[m_idx].used = 1
        st.models[m_idx].module_type = int(req["mod"])
        st.models[m_idx].rf_subproto = int(req.get("subproto", 0))

    st.src_st = int(req.get("st", 0))
    st.src_th = int(req.get("th", 0))
    st.src_tr = int(req.get("tr", 0))
    st.src_fn = int(req.get("fn", 0))
    st.btn_rocker = 1 if req.get("rocker") else 0
    st.btn_menu = 1 if req.get("menu") else 0
    st.btn_set = 1 if req.get("set") else 0

    for i in range(4):
        v = [st.src_st, st.src_th, st.src_tr, st.src_fn][i]
        st.ch_us[i] = int(1500 + v / 2)
    for i in range(4, 8):
        st.ch_us[i] = 2000 if st.btn_rocker else 1000
    st.max_ch = 16 if st.models[st.active_model].module_type == 2 else 6

    st.thr_mode = int(req.get("thr_mode", 1))
    st.thr_safe = 1 if req.get("thr_safe", True) else 0
    st.fresh = 1 if req.get("fresh", True) else 0
    st.stm_hb = 1 if req.get("stm_hb", True) else 0
    st.telem_hz = int(req.get("telem_hz", 6928))

    st.bat_usb = 1 if req.get("bat_usb", False) else 0
    st.bat_mv = int(req.get("bat_mv", 7850))
    st.bat_pct = 0 if st.bat_usb else est_2s_pct(st.bat_mv)
    st.bat_warn = 0 if st.bat_usb else (1 if st.bat_mv <= 6800 else 0)
    st.bat_crit = 0 if st.bat_usb else (1 if st.bat_mv <= 6400 else 0)

    st.cyrf_ok = 1 if req.get("cyrf_ok", True) else 0
    st.cyrf_binding = 1 if req.get("cyrf_binding", False) else 0

    st.crsf_active = 1 if st.models[st.active_model].module_type == 2 else 0
    st.crsf_link = 1 if req.get("crsf_link", True) else 0
    st.crsf_lq = int(req.get("crsf_lq", 99))
    st.crsf_rssi = int(req.get("crsf_rssi", 48))
    st.crsf_snr = int(req.get("crsf_snr", 8))
    st.crsf_dl_lq = int(req.get("crsf_dl_lq", 98))
    st.crsf_pwr_mw = int(req.get("crsf_pwr_mw", 100))
    st.crsf_baud = int(req.get("crsf_baud", 921600))
    st.crsf_rate_hz = int(req.get("crsf_rate", 500))
    st.crsf_locked = 1 if req.get("crsf_locked", True) else 0
    st.crsf_sup = 1 if req.get("crsf_sup", False) else 0
    st.crsf_tx = int(req.get("crsf_tx", 14280))

    st.vbatt_valid = 1 if req.get("vbatt_valid", True) else 0
    st.vbatt_dv = int(req.get("vbatt_dv", 164))
    st.vbatt_da = int(req.get("vbatt_da", 142))
    st.vbatt_mah = int(req.get("vbatt_mah", 1240))
    st.vbatt_pct = int(req.get("vbatt_pct", 68))

    st.gps_valid = 1 if req.get("gps_valid", True) else 0
    st.gps_lat_e7 = int(float(req.get("gps_lat", 37.77492)) * 1e7)
    st.gps_lon_e7 = int(float(req.get("gps_lon", -122.41942)) * 1e7)
    st.gps_spd_dkmh = int(req.get("gps_spd", 42)) * 10
    st.gps_hdg_cdeg = int(req.get("gps_hdg", 274)) * 100
    st.gps_alt_m = int(req.get("gps_alt", 125))
    st.gps_sats = int(req.get("gps_sats", 14))

    st.att_valid = 1 if req.get("att_valid", True) else 0
    st.att_roll_ddeg = int(req.get("roll", 12)) * 10
    st.att_pitch_ddeg = int(req.get("pitch", -5)) * 10
    st.att_yaw_ddeg = int(req.get("gps_hdg", 274)) * 10

    fm = str(req.get("fmode", "ANGLE"))[:15]
    st.fm_valid = 1 if fm else 0
    st.flight_mode = fm.encode("ascii", errors="ignore")

    st.vario_valid = 1 if req.get("vario_valid", True) else 0
    st.vario_cms = int(float(req.get("vario", 1.4)) * 100)
    st.baro_alt_valid = 1 if req.get("gps_valid", True) else 0
    st.baro_alt_dm = int(req.get("gps_alt", 125)) * 10
    st.wifi_sta = int(req.get("wifi_sta", 1))
    st.wifi_rssi = int(req.get("wifi_rssi", -58))
    st.wifi_ip = str(req.get("wifi_ip", "10.1.0.106"))[:15].encode("ascii", errors="ignore")
    st.arm_blocked = 1 if req.get("arm_blocked", False) else 0

    fb = (ctypes.c_uint8 * 1024)()
    out_scr = ctypes.c_int(0)
    out_cur = ctypes.c_int(0)
    out_alert = ctypes.c_int(0)
    out_bind_tog = ctypes.c_int(0)
    out_tp = ctypes.c_int(0)
    out_imu_zero = ctypes.c_int(0)
    sel = LIB.sim_update(ctypes.byref(st), fb, ctypes.byref(out_scr), ctypes.byref(out_cur),
                         ctypes.byref(out_alert), ctypes.byref(out_bind_tog), ctypes.byref(out_tp),
                         ctypes.byref(out_imu_zero))

    return {
        "fb": list(fb),
        "screen": out_scr.value,
        "telem_page": out_tp.value,
        "cursor": out_cur.value,
        "alert": out_alert.value,
        "bind_toggle": out_bind_tog.value,
        "imu_zero": out_imu_zero.value,
        "selected_model": sel,
        "bat_pct": st.bat_pct,
    }


class Handler(BaseHTTPRequestHandler):
    def log_message(self, fmt, *args):
        pass

    def do_GET(self):
        if self.path == "/" or self.path.startswith("/?"):
            data = open(HTML_PATH, "rb").read()
            self.send_response(200)
            self.send_header("Content-Type", "text/html; charset=utf-8")
            self.send_header("Content-Length", str(len(data)))
            self.end_headers()
            self.wfile.write(data)
            return
        self.send_error(404)

    def do_POST(self):
        n = int(self.headers.get("Content-Length", "0"))
        body = json.loads(self.rfile.read(n) or b"{}")
        if self.path == "/api/screen":
            LIB.sim_set_screen(int(body.get("screen", 0)) % 5)
            resp = json.dumps({"ok": True}).encode()
        elif self.path == "/api/telem_page":
            LIB.sim_set_telem_page(int(body.get("tp", 0)) % 5)
            resp = json.dumps({"ok": True}).encode()
        elif self.path == "/api/frame":
            resp = json.dumps(render_frame(body)).encode()
        elif self.path == "/api/reset":
            LIB.sim_reset()
            resp = json.dumps({"ok": True}).encode()
        else:
            self.send_error(404)
            return
        self.send_response(200)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(resp)))
        self.end_headers()
        self.wfile.write(resp)


if __name__ == "__main__":
    port = int(sys.argv[1]) if len(sys.argv) > 1 else 8788
    srv = ThreadingHTTPServer(("127.0.0.1", port), Handler)
    print(f"TQi OLED Simulator (real C++ oled_ui.cpp) -> http://127.0.0.1:{port}/")
    srv.serve_forever()
