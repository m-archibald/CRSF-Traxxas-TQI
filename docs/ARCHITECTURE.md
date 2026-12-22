# Firmware & Hardware Architecture Options

Trade-offs captured during reverse engineering for converting the Traxxas TQi (`XVE-SA10044`) into an ELRS surface transmitter.

## Power Architecture (Chosen Approach — Updated)
```text
2S LiPo (6.0–8.4 V)
   └── [Main Power Switch / Fuse — upstream of split!]
          ├──► ELRS TX module (verify module VIN spec; some want ≥6.5–7 V for 1 W)
          └──► 5 V Buck (UBEC, with bulk caps)
                    ├──► Traxxas BAT+ (feeds stock VR1 U1206-33 → 3.3 V for STM8 + pots)
                    └──► [Schottky diode / jumper] ──► ESP32-C3 SuperMini 5V pin (onboard 3.3 V LDO)
                    └── Common GND tied to ELRS GND + Traxxas VSS + ESP32-C3 GND
```
- **Why 5 V buck → `BAT+` *and* SuperMini `5V` pin:**
  - Keeps `VR1` (`U1206-33`) cool (`(5.0 − 3.3) × ~0.03 A ≈ 0.05 W`) with good dropout headroom (`1.7 V`).
  - **Isolates Wi-Fi RF TX spikes from the STM8's `3.3 V` ADC reference rail** — the ESP32-C3 runs off its own onboard `3.3 V` LDO fed by the capped `5 V` buck.
  - Protects `PB4`/`PB5` battery-sense dividers (raw `8.4 V` on `BAT+` would drive ~`4.2 V` into `PB4`, above `3.3 V`!).
  - Keeps `C24` (`476J` = 47 µF, 6.3 V tantalum) safely within rating.
  - Switch **upstream** of the split so turning the radio off disconnects both the ELRS module and ESP32-C3.
- **USB-C backfeed protection:** Put a **Schottky diode** (or disconnect jumper) between the `5 V` buck and the SuperMini `5V` pin so plugging USB-C into the SuperMini never backfeeds the buck (or vice versa).
- **Higher Wi-Fi TX power:** Running off the capped `5 V` buck removes `VR1` heat and STM8 ADC ripple limits, so higher TX power (`15–19.5 dBm`) works cleanly during config. The remaining bottleneck is the SuperMini's tiny onboard `3.3 V` LDO (`~300–500 mA` burst): add `47–100 µF` near the `5V`/`GND` pins if you ever see brownout resets during Wi-Fi association, and still prefer **Wi-Fi off / low power while actively driving** next to your 2.4 GHz RC antenna.
- **2S voltage monitoring:** Since `BAT+` sits flat at `5.0 V`, route switched 2S `BAT+` through **`20 kΩ` (high side) + `6.8 kΩ` (low side)** (`1%` metal film) into **`GPIO0` (`ADC1_CH0`)** — `8.4 V → 2.13 V`, `7.4 V → 1.88 V`, `6.6 V → 1.68 V`, `12.6 V (3S-safe) → 3.20 V`, `R_thev = 5.07 kΩ`, `0.31 mA` @ `8.4 V` (`V_bat ≈ V_gpio0 × 3.941`).
- **RF quietness:** Hold **`PD2` (`CYRF6936 RST`) HIGH** in ELRS-only firmware so the stock 2.4 GHz radio stays off and quiet next to the ELRS antenna.
- **RF burst decoupling:** Add `100–470 µF` electrolytic + `100 nF` ceramic near the ELRS 2S input; keep buck inductor/switching leads away from the steering/throttle pot wires.

## ESP32-C3 SuperMini Pin Map (Final)
| ESP32-C3 Pin | Connected To | Notes |
| --- | --- | --- |
| `GPIO1` | STM8 `TX3` (`PD5`, Header Pin 2) | `UART1` RX (`1,000,000` baud `8N1`, quiet on boot) |
| `GPIO10` | STM8 `RX3` (`PD6`, Header Pin 3) | `UART1` TX (non-strapping, quiet on boot) |
| `GPIO21` | ELRS / mLRS RX | `UART0` TX (CRSF `115200`/`400k`/`921.6k`; brief `115200` ROM banner ignored by CRSF CRC) |
| `GPIO20` | ELRS / mLRS TX | `UART0` RX (CRSF telemetry + `0x3A/0x10` phase lock) |
| `GPIO7` | `MPU-6050` `INT` | Data-ready interrupt (active, `WHO=0x68`, `200 Hz` fusion) |
| `GPIO6` | I²C `SDA` | All-blue `128×32` `SSD1306` OLED (`0x3C`, `flip=1`) + `MPU-6050` (`0x68`, onboard `2.2 kΩ` pull-ups) |
| `GPIO5` | I²C `SCL` | Shared I²C bus clock (`400 kHz`) |
| `GPIO4` | STM8 `SWIM` (`PD1`, Header Pin 5) | Onboard SWIM flasher + `680 Ω` pull-up; Hi-Z when idle |
| `GPIO3` | STM8 `NRST` (Header Pin 6) | Active-low reset pulse for SWIM entry/recovery; Hi-Z when idle |
| `GPIO0` | `2S Vbat` (`ADC1_CH0`) | `20 kΩ` (high, switched 2S+) / `6.8 kΩ` (low, GND) → `8.4 V = 2.13 V` (`3S`-safe) |
| `GPIO2` | Unused | Strapping pin (leave free so boot is never pulled LOW) |
| `GPIO8` / `GPIO9` | Onboard LED / `BOOT` | Strapping pins (leave free) |
| `USB-C` | Debug / CLI | Native USB Serial/JTAG (`HWCDC`) |

## Option 1: `STM8S207` as Dumb Scanner → UART → RP2040 (Pico / RP2040-Zero)
- `STM8S207` does one small job (~200 lines of C): oversample `AIN0–AIN3` (4×–16×), debounce `PA6`/`PB6`/`PB7`, drive `PD7`/`PG1` LEDs, hold `PD2` HIGH, and stream a small binary frame (header + seq + pots + switches + CRC-8) over `UART3` `TX3` (`PD5`) at `250–500 Hz` (e.g., `230400` baud ≈ `0.4 ms` per 10-byte frame).
- **RP2040** handles: OLED/LCD screen, mixing, expo, dual-rate, trims/sub-trims, model memory, battery alarm, **USB** (UF2 drag-and-drop updates, config UI, **USB HID joystick** for RC sims), failsafe, and **CRSF** output.
- **CRSF advantage:** RP2040 **PIO** cleanly handles *either* standard non-inverted `3.3 V TX/RX` pads *or* **inverted single-wire half-duplex** JR-bay CRSF.
- **ADC advantage:** Letting `STM8S207` sample the pots avoids RP2040 ADC DNL glitches and leaves all stock pot/switch wiring untouched.
- **Safety requirement:** RP2040 must enforce a **`50–100 ms` UART timeout / CRC-fail failsafe → neutral throttle** (plus configure the ELRS receiver's own failsafe to neutral throttle).
- **Updates:** RP2040 *could* implement SWIM over PIO or a small `UART3` bootloader, though once the dumb scanner works on the `STM8`, it rarely needs updating (and the 6-pin header keeps ST-LINK access easy).

## Option 2: `STM8S207` → Direct CRSF (No Screen)
- Lowest complexity, fewest parts, lowest power and latency—best for a dedicated single-car basher/crawler radio.
- Hardcoded channel layout (or trim/MF knob adjustments), **ELRS bind phrase** avoids needing a Lua menu.
- **Hardware check:** `STM8S207` UART **cannot** invert TX/RX in hardware:
  - Internal-style ELRS pads (`3.3 V` non-inverted full-duplex `TX`/`RX`) connect directly to `TX3`/`RX3`.
  - JR-bay single-wire inverted half-duplex CRSF requires an external 1-transistor/74HC1G04 inverter + diode/resistor.

## Bit-Banged I²C on the 6-Pin Header (`C43`)
- **`NRST` (Pin 6):** **CANNOT** be used as GPIO/I²C—dedicated hardware reset (no option bit to remap).
- **If `UART3` is disabled:** `TX3` (`PD5`) + `RX3` (`PD6`) are free for open-drain bit-banged I²C (`4.7 kΩ` pull-ups to `3.3 V`), leaving `SWIM` untouched.
- **If `UART3` is TX-only (`UART3_CR2.REN = 0`):** `RX3` (`PD6`) stays free, and `SWIM` (`PD1`) can be released via `CFG_GCR.SWD = 1` **only after a 1–2 s boot delay** (otherwise you lock out ST-LINK!).
- For open-drain bit-banging on STM8: toggle `DDR=1, ODR=0` to pull LOW and `DDR=0, CR1=0` (floating) to release HIGH—never actively drive `1` on a shared I²C bus.

## Throttle 50/50 ↔ 70/30 Safety Note
- The 50/50 ↔ 70/30 switch is **purely mechanical** (no GPIO pin)—it shifts the throttle pot neutral on `PB2` (`AIN2`) between **`~549` (`1.77 V`)** in 50/50 and **`~751` (`2.42 V`)** in 70/30 (`Δ = 202`).
- **Do not** blindly auto-calibrate throttle neutral at boot without checking it sits inside a known window—otherwise flipping the switch before power-on could command accidental forward/reverse throttle. Store calibrated constants in EEPROM (`1.5 KB` available).

## What the Onboard `CYRF6936` Can & Cannot Do
- **Cannot:** talk wirelessly to `ESP32-C3` / Wi-Fi / Bluetooth / PC BT; expose raw I/Q; act as an SDR.
- **Can:**
  - Talk to another `CYRF6936` (Traxxas TQ/TQi, Spektrum DSM2/DSMX, Walkera Devo, or a DIY `CYRF6936` USB dongle for PC wireless serial/HID).
  - Run a coarse **2.4 GHz RSSI energy scanner** (`1 MHz` steps, read `RSSI_ADR` `0x13`).
  - Be driven directly over `3.3 V` SPI by an `ESP32-C3` / `RP2040` if wired across.
- *(Note: the separate **Traxxas Link `#6511` `CC2640`** module **is** native BLE and can talk wirelessly to an `ESP32-C3` or PC/phone.)*

## Silicon-Verified Hardware & Firmware Findings
All items below were verified directly on the live `XVE-SA10044` (`STM8S207S8T6C`) + `ESP32-C3 SuperMini` hardware:

- **STM8S207S8 `TIM2` register offsets:** No 2-byte reserved gap on this silicon — `EGR=0x5304`, `CNTRH/CNTRL=0x530A/0B`, `PSCR=0x530C`, `ARRH/ARRL=0x530D/0E`. (Older ST header offsets hung `delay_us()`.)
- **STM8 `UART3_RX` ISR (`IRQ 21`):** Polling `UART3_RX` at `1 Mbit/s` overran during the `22.8 µs` frame-build gap. Switching to an `IRQ 21` RX ring buffer (64 B) yields **`6,932 Hz`** sustained telemetry (`~83%` of wire max) with **`0` CRC errors / `0` drops**.
- **STM8 `SWIM` flasher (`GPIO4`/`GPIO3` + `680 Ω` pull-up):** `DM_CSR2.STALL` (`0x08`) persists across `NRST` while `SWIM_DM` is active. `exitSwimAndReset()` explicitly clears `DM_CSR2=0x00` and `SWIM_CSR=0x80` (and hot-attaches after `NRST` on flash) so the STM8 auto-resumes cleanly. USB-CDC writes are paced at `64 B / 12 ms`.
- **Traxxas `CYRF6936` RF priority:** `cyrf_ok=1` (`FRAMING_CFG==0xA5`), real 6-byte `MFG_ID` cached in EEPROM `0x4000..0x4006`. `tdiv=80` keeps RF timing priority while the ESP32 uses a `350 ms` display freshness window only for `CYRF` (`ELRS/CRSF` keeps strict `50 ms` No-Pulses failsafe).
- **ESP32-C3 Wi-Fi STA + AP fallback:** `WiFi.mode()` must run before `_server.begin()` (avoids lwIP `Invalid mbox`). `WiFi.setSleep(false)` + `esp_wifi_set_ps(WIFI_PS_NONE)` dropped STA ping from `~350 ms` → `10–27 ms`. Serving gzipped HTML (`web_ui_html_gz.h`, `~16.6 KB`) loads the full WebUI in `~0.27 s`. `WiFi.config()` + `WiFi.setHostname()` before `WiFi.mode(WIFI_STA)` plus `esp_netif_set_hostname()` ensures DHCP Option 12 advertises `tqi` on every boot.
- **Wi-Fi OTA & Remote CLI:** `POST /api/fw/esp` updates ESP32-C3 app flash over Wi-Fi in `~12 s` while preserving LittleFS (`models`, `cal`, `Wi-Fi`, `IMU`). `POST /api/cli` exposes instant debug commands (`stats`, `crsf`, `crsf wifi`, `mpu`, `bat`, `status`, `info`, `models`, `rf`, `ip`, `wifi`, `oled`, `cal`).
- **All-blue `128×32` `SSD1306` OLED (`0x3C`, `flip=1`):** Mounted upside down (hardware `0xA0`/`0xC0`), no yellow band. Screens cycle via `MENU`: `HOME → STICKS → TELEM (5 CRSF sub-pages / Traxxas bind) → MODELS → SYS (IP, RSSI, STM8 Hz, SET*:IMU0)`. `MENU`/`SET` are reserved exclusively for OLED UI (removed from mixer enums).
- **`MPU-6050` (`0x68`, `WHO=0x68`, `INT=GPIO7`):** `200 Hz` complementary gravity-vector filter + drift-free DJI-style world-Z yaw rate. Verified right-handed radio axis map: **`(+Y, -Z, -X)`** (`fwd=+2`, `right=-3`, `up=-1`), `+roll = tilted RIGHT`. Tuning sliders & axis remap live in **Inputs → Motion Controller**.
- **DJI MC3 70/30 trigger & Arm Guard:** Per-model `mc3_rev_db`, `mc3_turn_db`, `mc3_fwd_db` shape `MC3_FWD` and the `TRG ENGAGED` gate (light pull unlocks turning while hovering; further pull ramps forward; push forward = full-strength reverse; `ST` wheel = altitude, no strafe). Per-model `arm_guard` (default ON for `ELRS Quad`) holds `SW` LOW and flashes `ARM BLK!` until `ROCKER` is cycled OFF once.
- **ELRS Wi-Fi CRSF trigger:** Non-blocking `0x28` (`DEVICE_PING`) → `0x29` (`field_count`) → `0x2C`/`0x2B` parameter scan → `0x2D` (`WRITE` `0x01`/`0x04`) finds and executes the module's `"WiFi"` command without hardcoding a version-specific parameter index. `BOOT` pin on the ELRS module does not need to be wired.
