#!/usr/bin/env python3
"""Generate minimal STM8S207S8 firmware that turns the Green LED (PD7) ON."""
from pathlib import Path

buf = bytearray(0x90)
# Reset vector at 0x8000: INT 0x008080
buf[0:4] = bytes([0x82, 0x00, 0x80, 0x80])

# Code at 0x8080:
#   - Leave PD1 (SWIM) pull-up enabled (CR1=0x02)
#   - Drive PD7 LOW open-drain (Green LED ON)
#   - Loop forever so SWIM remains easy to attach
code = bytes([
    0xA6, 0x00,        # LD A, #0x00
    0xC7, 0x50, 0x0F,  # LD GPIOD_ODR (0x500F), A  -> PD7=0
    0xA6, 0x02,        # LD A, #0x02
    0xC7, 0x50, 0x12,  # LD GPIOD_CR1 (0x5012), A  -> PD1 pull-up ON, PD7 open-drain
    0xA6, 0x80,        # LD A, #0x80
    0xC7, 0x50, 0x11,  # LD GPIOD_DDR (0x5011), A  -> PD7 output LOW (Green ON)
    0x20, 0xFE,        # JRA . (infinite loop)
])
buf[0x80:0x80 + len(code)] = code

out = Path(__file__).parent / "green_on.bin"
out.write_bytes(buf)
print(f"Wrote {out} ({len(buf)} bytes)")
