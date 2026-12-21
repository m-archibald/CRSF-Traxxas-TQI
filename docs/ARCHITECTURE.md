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
| `GPIO7` | `MPU-6050` `INT` | Data-ready interrupt (future IMU driver) |
| `GPIO6` | I²C `SDA` | `0.96"` OLED (`0x3C`) + `MPU-6050` (`0x68`, onboard `2.2 kΩ` pull-ups) |
| `GPIO5` | I²C `SCL` | Shared I²C bus clock |
| `GPIO4` | STM8 `SWIM` (`PD1`, Header Pin 5) | Kept `INPUT` / Hi-Z until SWIM flasher is implemented |
| `GPIO3` | STM8 `NRST` (Header Pin 6) | Kept `INPUT` / Hi-Z until SWIM flasher is implemented |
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
