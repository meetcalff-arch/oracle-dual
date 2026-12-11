ifeq ($(strip $(DEVKITARM)),)
$(error Set DEVKITARM, e.g. export DEVKITARM=/opt/devkitpro/devkitARM)
endif
DEVKITPRO ?= /opt/devkitpro

TARGET     := oracle_dual
BUILD      := build

CC         := $(DEVKITARM)/bin/arm-none-eabi-gcc
3DSXTOOL   := $(DEVKITPRO)/tools/bin/3dsxtool
SMDHTOOL   := $(DEVKITPRO)/tools/bin/smdhtool
BANNERTOOL ?= bannertool
MAKEROM    ?= makerom

ARCH       := -march=armv6k -mtune=mpcore -mfloat-abi=hard -mtp=soft
CFLAGS     := -O3 -DNDEBUG -Wall -std=gnu11 $(ARCH) -D__3DS__ -ffunction-sections \
              -I$(DEVKITPRO)/libctru/include -I$(DEVKITPRO)/portlibs/3ds/include \
              -Isource -Ignuboy -include source/compat.h -Wno-error=implicit-function-declaration \
              -D_GNU_SOURCE -DIS_LITTLE_ENDIAN -fno-strict-aliasing \
              -Wno-error=int-conversion -Wno-error=incompatible-pointer-types -Wno-error=implicit-int

LDFLAGS    := -specs=3dsx.specs -g $(ARCH) -Wl,--gc-sections \
              -L$(DEVKITPRO)/libctru/lib -L$(DEVKITPRO)/portlibs/3ds/lib \
              -lcitro2d -lcitro3d -lctru -lm

GNUBOY     := lcd refresh lcdc palette cpu mem rtc hw sound loader save debug \
              rccmds rcvars rcfile rckeys exports split path inflate miniz_tinfl events keytable fastmem
XZ         := xz_crc32 xz_crc64 xz_dec_lzma2 xz_dec_stream xz_dec_bcj

SRC        := source/main.c source/ages.c source/emu_gnuboy.c \
              $(addprefix gnuboy/,$(addsuffix .c,$(GNUBOY))) \
              $(addprefix gnuboy/xz/,$(addsuffix .c,$(XZ)))
OBJ        := $(patsubst %.c,$(BUILD)/%.o,$(SRC))

all: $(TARGET).3dsx $(TARGET).cia

$(TARGET).3dsx: $(TARGET).elf $(BUILD)/$(TARGET).smdh
	$(3DSXTOOL) $< $@ --smdh=$(BUILD)/$(TARGET).smdh

$(TARGET).cia: $(TARGET).elf $(BUILD)/$(TARGET).smdh $(BUILD)/banner.bnr
	$(MAKEROM) -f cia -o $@ -elf $< -rsf meta/app.rsf -icon $(BUILD)/$(TARGET).smdh -banner $(BUILD)/banner.bnr -target t

$(BUILD)/$(TARGET).smdh: meta/icon.png
	@mkdir -p $(dir $@)
	$(SMDHTOOL) --create "Oracle of Ages Dual" "Dual-Screen GBC Player" "Oracle Dual" $< $@

$(BUILD)/banner.bnr: meta/banner.png
	@mkdir -p $(dir $@)
	$(BANNERTOOL) makebanner -i $< -a meta/silence.wav -o $@

$(TARGET).elf: $(OBJ)
	$(CC) $(OBJ) $(LDFLAGS) -o $@

$(BUILD)/%.o: %.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

clean:
	rm -rf $(BUILD) $(TARGET).elf $(TARGET).3dsx $(TARGET).cia

.PHONY: all clean
