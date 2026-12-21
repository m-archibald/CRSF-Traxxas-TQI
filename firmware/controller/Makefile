SDCC      := $(firstword $(shell command -v sdcc) $(HOME)/.platformio/packages/toolchain-sdcc/bin/sdcc)
TARGET    := tqi_controller
SRCS      := main.c cyrf6936.c traxxas_rf.c
OBJS      := $(SRCS:.c=.rel)
CFLAGS    := -mstm8 --std-c99 --opt-code-speed -I. $(EXTRA_CFLAGS)
STM8FLASH := ../../tools/stm8flash

.PHONY: all clean flash reset size

all: $(TARGET).ihx

%.rel: %.c stm8s207.h cyrf6936.h traxxas_rf.h
	$(SDCC) $(CFLAGS) -c $< -o $@

$(TARGET).ihx: $(OBJS)
	$(SDCC) $(CFLAGS) -o $(TARGET).ihx $(OBJS)

size: $(TARGET).ihx
	@grep -E "^(HOME|GSINIT|GSFINAL|CONST|INITIALIZER|CODE|DATA|INITIALIZED)" $(TARGET).map || true

flash: $(TARGET).ihx
	$(STM8FLASH) -c stlinkv2 -p stm8s207s8 -w $(TARGET).ihx

reset:
	openocd -f interface/stlink-dap.cfg -f target/stm8s.cfg \
		-c "adapter speed 363; reset_config srst_nogate connect_assert_srst; init; reset run; shutdown"

clean:
	rm -f $(TARGET).ihx $(TARGET).map $(TARGET).lk $(TARGET).cdb $(TARGET).adb *.rel *.asm *.lst *.rst *.sym
