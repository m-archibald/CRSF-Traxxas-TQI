#!/usr/bin/env python3
import subprocess, sys

PORTS = {"PA": 0x5000, "PB": 0x5005, "PC": 0x500A, "PD": 0x500F, "PE": 0x5014}
CLK_PCKENR1 = 0x50C7
SPI_CR1 = 0x5200
SPI_CR2 = 0x5201
SPI_SR  = 0x5203
SPI_DR  = 0x5204

# Candidate CS pins (skip pots PB0..3, bat PB4..5, switches PB6,7,PA6, SWIM PD1, UART3 PD5,6, Green PD7, SPI PC5..7)
CANDIDATES = [
    ("PA", 3), ("PA", 4), ("PA", 5),
    ("PC", 1), ("PC", 2), ("PC", 3), ("PC", 4),
    ("PD", 0), ("PD", 2), ("PD", 3), ("PD", 4),
    ("PE", 5), ("PE", 6),
]

PROBES = [
    ("CYRF_00", [0x00, 0x00]),
    ("CYRF_10", [0x10, 0x00]),
    ("CYRF_11", [0x11, 0x00]),
    ("CC25_PN", [0xF0, 0x00]),
    ("CC25_VS", [0xF1, 0x00]),
    ("NRF_CFG", [0x00, 0x00]),
]

def run_scan(rst_override=None):
    cmds = [
        # Enable all peripheral clocks in CLK_PCKENR1 (incl SPI bit 1)
        f"stm8s.cpu write_memory {CLK_PCKENR1} 8 {{0xFF}}",
        # Configure PC5(SCK)=out, PC6(MOSI)=out, PC7(MISO)=in PU
        "stm8s.cpu write_memory 0x500A 8 {0x00}",  # PC_ODR
        "stm8s.cpu write_memory 0x500D 8 {0xE0}",  # PC_CR1: push-pull PC5/6, PU PC7
        "stm8s.cpu write_memory 0x500C 8 {0x60}",  # PC_DDR: PC5, PC6 out; PC7 in
        # Set all candidate CS pins HIGH (push-pull) so only one is active at a time
        "stm8s.cpu write_memory 0x5000 8 {0x38}; stm8s.cpu write_memory 0x5003 8 {0x38}; stm8s.cpu write_memory 0x5002 8 {0x38}", # PA3,4,5
        "stm8s.cpu write_memory 0x500A 8 {0x1E}; stm8s.cpu write_memory 0x500D 8 {0xFE}; stm8s.cpu write_memory 0x500C 8 {0x7E}", # PC1..4 out HIGH, PC5,6 out LOW, PC7 in
        "stm8s.cpu write_memory 0x500F 8 {0x1D}; stm8s.cpu write_memory 0x5012 8 {0x1F}; stm8s.cpu write_memory 0x5011 8 {0x1D}", # PD0,2,3,4 out HIGH (PD7 in)
        "stm8s.cpu write_memory 0x5014 8 {0x60}; stm8s.cpu write_memory 0x5017 8 {0x60}; stm8s.cpu write_memory 0x5016 8 {0x60}", # PE5,6 out HIGH
        # SPI master, mode 0 (CPOL=0, CPHA=0), fMASTER/16 (~125 kHz @ 2 MHz default HSI/8), SSM=1, SSI=1, SPE=1
        f"stm8s.cpu write_memory {SPI_CR2} 8 {{0x03}}", # SSM=1, SSI=1
        f"stm8s.cpu write_memory {SPI_CR1} 8 {{0x5C}}", # SPE=1, BR=011 (/16), MSTR=1
    ]

    if rst_override:
        rp, rb, rval = rst_override
        base = PORTS[rp]
        mask = 1 << rb
        if rval == 0:
            cmds.append(f"set r [stm8s.cpu read_memory {base} 8 1]; stm8s.cpu write_memory {base} 8 [expr {{$r & ~{mask}}}]")
        else:
            cmds.append(f"set r [stm8s.cpu read_memory {base} 8 1]; stm8s.cpu write_memory {base} 8 [expr {{$r | {mask}}}]")
        cmds.append("sleep 10")

    for pname, bit in CANDIDATES:
        if rst_override and (pname, bit) == (rst_override[0], rst_override[1]):
            continue
        base = PORTS[pname]
        mask = 1 << bit
        # Pull CS LOW
        cmds.append(f"set odr [stm8s.cpu read_memory {base} 8 1]")
        cmds.append(f"stm8s.cpu write_memory {base} 8 [expr {{$odr & ~{mask}}}]")
        cmds.append("sleep 1")
        for label, tx in PROBES:
            # Flush RX
            cmds.append(f"stm8s.cpu read_memory {SPI_DR} 8 1")
            rx_parts = []
            for b in tx:
                cmds.append(f"stm8s.cpu write_memory {SPI_DR} 8 {{{b}}}")
                cmds.append("sleep 1")
                rx_parts.append(f"[stm8s.cpu read_memory {SPI_DR} 8 1]")
            # Toggle CS high between transactions? Actually keep per-probe CS pulse!
            cmds.append(f'echo "RES {pname}{bit} {label} ' + " ".join(rx_parts) + '"')
            cmds.append(f"stm8s.cpu write_memory {base} 8 [expr {{$odr | {mask}}}]")
            cmds.append(f"stm8s.cpu write_memory {base} 8 [expr {{$odr & ~{mask}}}]")
        # Release CS HIGH
        cmds.append(f"stm8s.cpu write_memory {base} 8 [expr {{$odr | {mask}}}]")

    # Restore SPI off & PC5..7 inputs
    cmds.append(f"stm8s.cpu write_memory {SPI_CR1} 8 {{0x00}}")
    cmd = ["openocd", "-f", "interface/stlink-dap.cfg", "-f", "target/stm8s.cfg", "-c",
           "adapter speed 363; reset_config srst_nogate connect_assert_srst; init; halt; " + "; ".join(cmds) + "; shutdown"]
    res = subprocess.run(cmd, capture_output=True, text=True, timeout=30)
    if res.returncode != 0:
        print("ERR:", res.stderr[-500:], file=sys.stderr)
        sys.exit(1)
    by_pin = {}
    for line in (res.stdout + res.stderr).splitlines():
        if line.startswith("RES "):
            parts = line.split()
            pin, label = parts[1], parts[2]
            vals = [int(x, 16) for x in parts[3:]]
            by_pin.setdefault(pin, {})[label] = vals
    return by_pin

def print_results(title, by_pin):
    print(f"=== {title} ===")
    hits = 0
    for pin, res in by_pin.items():
        # Highlight any pin returning something other than all 0x00 or all 0xFF
        flat = [v for vals in res.values() for v in vals]
        interesting = any(v not in (0x00, 0xFF) for v in flat)
        if interesting:
            hits += 1
            s = " | ".join(f"{k}=[{','.join(f'{v:02X}' for v in vals)}]" for k, vals in res.items())
            print(f"  * {pin:4s}: {s}")
    if hits == 0:
        print("  (all pins returned only 0x00 or 0xFF)")

r = run_scan()
print_results("SPI Scan (all candidates idle HIGH)", r)
