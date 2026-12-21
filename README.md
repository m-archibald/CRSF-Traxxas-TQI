# Traxxas TQi (`XVE-SA10044`) Hardware Reverse Engineering

Verified pinout, power notes, tooling, and test firmware for the Traxxas TQi 2.4 GHz transmitter mainboard.

## Board Identification
- **FCC ID:** `XVE-SA10044`
- **IC:** `8668A-SA10044`
- **Model:** `65XX`
- **PCB silkscreen:** `TRX_328-XMIT-3_PCB REV 4 (SA13149)`
- **Host MCU:** **STMicroelectronics `STM8S207S8T6C`** (LQFP-44, 64 KB Flash, 6 KB RAM, 1.5 KB EEPROM, up to 24 MHz, 3.3 V on this board)
  - 96-bit Unique ID (`0x48CD`): `00 03 00 45 12 47 35 33 39 37 35 39`
  - Shipped with Read-Out Protection (`OPT0 = 0xAA`) enabled — now **unlocked & erased**.
- **RF Transceiver (under metal shield):** **Cypress / Infineon `CYRF6936`** (verified via live SPI R/W and hardware reset; default `CHANNEL_ADR` `0x00` = `0x48`, `0x10` = `0xA5`, `0x11` = `0x04`, `0x12` = `0x0A`, `0x14` = `0xA4`)
- **Voltage Regulator (`VR1`):** `U1206-33` (`51002M`) — 3.3 V fixed LDO linear regulator (SOT-223)
  - `C24` (`476J`): 47 µF, 6.3 V tantalum (on `3.3 V` output side of `VR1`)
- **Optional Link Module:** Traxxas Link Wireless Module (`#6511`, FCC `XVE-TRX1018`, TI **CC2640** BLE) plugs into the 6-pin header below `C43` via `UART3`.

## Verified Pin Map (`STM8S207S8T6C`)

| Subsystem | Function | Pin / Channel | Verified Behavior / Notes |
| --- | --- | --- | --- |
| **Radio (`CYRF6936`)** | `SPI_SCK` | **`PC5`** | Hardware SPI |
| | `SPI_MOSI` | **`PC6`** | Hardware SPI |
| | `SPI_MISO` | **`PC7`** | Hardware SPI |
| | `CS` / `SS` | **`PE5`** | **Active-LOW** |
| | `RST` | **`PD2`** | **Active-HIGH** (hold `0` to run, pulse `1` to reset) |
| **Analog Controls** | Steering pot | **`PB0` (`AIN0`)** | `469` (`1.51 V`) center → `1006` (`3.25 V`) full right |
| | Trim pot | **`PB1` (`AIN1`)** | `348` (`1.12 V`) baseline → `1023` (`3.30 V`) full right |
| | Throttle pot | **`PB2` (`AIN2`)** | `549` (`1.77 V`) center in **50/50**, `751` (`2.42 V`) center in **70/30** → `39` (`0.13 V`) full throttle |
| | 50/50 ↔ 70/30 switch | *(mechanical only)* | No GPIO pin — physically shifts the throttle trigger neutral (`AIN2`: `549` ↔ `751`, `Δ = 202`) |
| | Multi-Function pot | **`PB3` (`AIN3`)** | `558` (`1.80 V`) baseline → `1023` (`3.30 V`) full right |
| **Battery Sense** | `BAT+` divider #1 | **`PB4` (`AIN4`)** | ~2:1 (`1.42 V` @ `3.25 V` vs `2.97 V` @ ~`6 V` bat) |
| | `BAT+` divider #2 | **`PB5` (`AIN5`)** | ~2.3:1 (`1.61 V` @ `3.25 V` vs `2.57 V` @ ~`6 V` bat) |
| **Digital Controls** | 2-pos switch | **`PB6` (`AIN6`)** | Active-LOW (`1 → 0`, `720 → 0`); enable internal pull-up `CR1=1` |
| | `MENU` button | **`PA6`** | Active-LOW (`1 → 0`); enable internal pull-up `CR1=1` |
| | `SET` button | **`PB7` (`AIN7`)** | Active-LOW (`1 → 0`, `822 → 0`); enable internal pull-up `CR1=1` |
| **Status LED** | Green LED | **`PD7`** | **Active-LOW** (`0` = ON, `1`/input = OFF) |
| | Red LED | **`PG1`** | **Active-LOW** (`0` = ON, `1`/input = OFF) — pin 33; `PG0`/`PG1` (`0x501E`) *are* bonded on `STM8S207S8` LQFP-44 |
| **6-Pin Header (`C43`)** | `VDDIO1` (`3.3 V`) | Pin **1** (far left) | `3.3 V` rail |
| | `UART3_TX` (`TX3`) | **`PD5`** (Pin **2**) | Confirm trace to Pin 2 before wiring |
| | `UART3_RX` (`RX3`) | **`PD6`** (Pin **3**) | Free GPIO if `UART3_CR2.REN = 0` |
| | `VSS` (`GND`) | Pin **4** | Common ground |
| | `SWIM` | **`PD1`** (Pin **5**) | Debug / programming |
| | `NRST` | **`NRST`** (Pin **6**, far right) | Hardware reset (Pin 1 on LQFP-44, via `R2`) |

### Key LQFP-44 Power / Programming Pins
- **Pin 1:** `NRST` → right pad of `R2`
- **Pin 4:** `VSSIO_1` (GND)
- **Pin 5:** `VSS` (GND)
- **Pin 6:** `VCAP` → right pad of `C30` (~1.8 V core regulator cap — **do not** apply 3.3 V here)
- **Pin 7:** `VDD` (3.3 V) → right pad of `C32`
- **Pin 8:** `VDDIO_1` (3.3 V)
- **Pin 38:** `PD1 / SWIM`

## Power & ELRS Mod Notes
- **Stock input:** 4× AA (`4.8 V` NiMH / `6.0 V` alkaline). `PB4`/`PB5` read `BAT+` through ~2:1 / ~2.3:1 dividers.
- **2S LiPo + ELRS plan:**
  - Put the main power switch **upstream** of the split so switching off disconnects the ELRS module too.
  - **2S LiPo (6.0–8.4 V)** → ELRS TX module directly (verify module `VIN` spec).
  - **2S LiPo → 5 V buck (UBEC)** → Traxxas `BAT+` (keeps `VR1` cool and keeps `PB4`/`PB5` safely below `3.3 V`; add your own `100 kΩ / 47 kΩ` divider to an unused ADC pin if you want real 2S voltage monitoring).
  - **Hold `PD2` (`CYRF6936 RST`) HIGH** in ELRS-only firmware to keep the stock 2.4 GHz radio off and quiet.
- **Header is `3.3 V` logic only** — never connect 5 V UART directly to `TX3`/`RX3`.
- **STM8 UART speed:** up to `1 Mbit/s` @ 16 MHz internal HSI (`1.5 Mbit/s` @ 24 MHz external clock).

## Flashing & Debugging (WSL)
> **Note:** STM32CubeProgrammer does **not** support STM8/SWIM. Use `stm8flash`, `openocd`, or Windows STVP.

Pass ST-LINK/V2 into WSL (Windows Admin PowerShell):
```powershell
usbipd list
usbipd bind --busid <BUSID>
usbipd attach --wsl --busid <BUSID>
```

### Working OpenOCD command (`interface/stlink-dap.cfg`, `363 kHz`, `connect_assert_srst`)
```bash
openocd -f interface/stlink-dap.cfg -f target/stm8s.cfg \
  -c "adapter speed 363; reset_config srst_nogate connect_assert_srst; init; halt; shutdown"
```

### Working `stm8flash` commands (patched local binary in `tools/stm8flash`)
Upstream `vdudouyt/stm8flash` had `.option_bytes_size = 0` / `ROP_UNKNOWN` for `stm8s207s8`. See `tools/stm8flash-stm8s207s8.patch` (sets `option_bytes_size = 17`, `ROP_STM8S`).

```bash
# Flash Green-LED-ON test firmware
./tools/stm8flash -c stlinkv2 -p stm8s207s8 -w firmware/green_on.bin

# Reset and run
openocd -f interface/stlink-dap.cfg -f target/stm8s.cfg \
  -c "adapter speed 363; reset_config srst_nogate connect_assert_srst; init; reset run; shutdown"
```

- **Current flash state:** Unlocked & erased stock Traxxas firmware (irreversible), currently flashed with `firmware/green_on.bin` (keeps **Green LED `PD7`** solidly ON at boot with `PD1` pull-up preserved).
- **Option bytes (default/unlocked):** `00 00 ff 00 ff 00 ff 00 ff 00 ff 00 ff 00 ff 00 ff`

## Quick Resume (New Session)
1. Re-attach ST-LINK/V2 from Windows Admin PowerShell: `usbipd attach --wsl --busid <BUSID>` (confirm with `lsusb` → `0483:3748`).
2. Test SWIM connection: run the OpenOCD probe command below (expects `Target voltage: ~3.25 V`).
3. See [`docs/ARCHITECTURE.md`](docs/ARCHITECTURE.md) for the **Option 1 (STM8 → UART → RP2040)** vs **Option 2 (STM8 → direct CRSF)** plan, power design, and safety notes.
4. See [`docs/HARDWARE_NOTES.md`](docs/HARDWARE_NOTES.md) for full `STM8S207S8` specs, register addresses, `CYRF6936` power-on register dump, `#6511 CC2640` specs, ST-LINK gotchas, and FCC IDs.

## Files in This Repo
- `README.md` — this overview, verified pin map, flashing commands, and TODOs
- `docs/ARCHITECTURE.md` — 2S LiPo/ELRS power design, Option 1 vs Option 2, bit-banged I²C rules, 50/50↔70/30 safety, `CYRF6936` limits
- `docs/HARDWARE_NOTES.md` — `STM8S207S8` specs, register map, `CYRF6936` reset dump, `#6511 CC2640` specs, anomalies (`PA3`/`PC4`/`PC3`/`PG0`), OpenOCD/ST-LINK gotchas, FCC IDs
- `images/pcb_full.jpg` — full PCB photo
- `images/header_labeled.jpg` — 6-pin header (`C43`) pinout labels (`VDDIO1`, `TX3`, `RX3`, `VSS`, `SWIM`, `RST`)
- `images/stm8s207_pinout_annotated.png` — annotated LQFP-44 pinout overlay (corrected `Pin 4–8`: `VSSIO_1`, `VSS`, `VCAP`, `VDD`, `VDDIO_1`)
- `tools/probe.py` — GPIO & `ADC2` snapshot/diff helper via OpenOCD SWIM
- `tools/spi_scan.py` — `CYRF6936` SPI CS scan helper
- `tools/stm8flash` — patched `stm8flash` binary (with `tools/stm8flash-stm8s207s8.patch`)
- `tools/baseline.json` — saved baseline snapshot (50/50–70/30 probe)
- `firmware/build_green_on.py` / `firmware/green_on.bin` — minimal Green LED (`PD7`) ON test firmware

## Open TODOs
- [x] Unlock `STM8S207S8` (cleared `OPT0 = 0xAA` ROP)
- [x] Map all 4 pots, 2-pos switch, `MENU`, `SET`, 50/50↔70/30 (mechanical), `BAT+` dividers (`PB4`/`PB5`)
- [x] Identify RF IC (`CYRF6936`), `SPI` pins, `CS` (`PE5`), `RST` (`PD2`) through shield can
- [x] Find Green LED (`PD7`, active-LOW — pin 44) & Red LED (`PG1`, active-LOW — pin 33)
- [ ] Identify `PG0` (pin 32, sitting HIGH) and verify `PA3`/`PC4` (clamped LOW — likely GND straps)
- [ ] Identify `CYRF6936` `IRQ` pin (only needed if using the stock radio)
- [ ] Measure exact `PB4`/`PB5` resistor divider ratios against known `BAT+` voltage
- [ ] Confirm `TX3` (`PD5`) continuity directly to 6-pin header Pin 2
- [ ] Verify whether target ELRS TX module uses inverted half-duplex JR-bay CRSF or non-inverted `3.3 V TX/RX` pads
- [ ] Decide between Option 1 (`STM8` → UART → `RP2040`) vs Option 2 (`STM8` → direct CRSF)
- [ ] Install `sdcc` (`sudo apt install sdcc`) or PlatformIO `ststm8` for C firmware development
