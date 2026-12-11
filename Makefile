# Oracle of Ages dual-screen player (3DS homebrew)
# Needs: devkitARM, libctru, citro2d/citro3d (devkitPro 3ds-dev).
# The Game Boy Color core (gnuboy) is included in the gnuboy/ folder.
# Then:  make

ifeq ($(strip $(DEVKITARM)),)
$(error Set DEVKITARM, e.g. export DEVKITARM=/opt/devkitpro/devkitARM)
endif
DEVKITPRO ?= /opt/devkitpro

TARGET := oracle_dual
BUILD  := build

CC      := $(DEVKITARM)/bin/arm-none-eabi-gcc
3DSXTOOL:= $(DEVKITPRO)/tools/bin/3dsxtool

ARCH   := -march=armv6k -mtune=mpcore -mfloat-abi=hard -mtp=soft
CFLAGS := -O3 -DNDEBUG -Wall -std=gnu11 $(ARCH) -D__3DS__ -ffunction-sections \
          -I$(DEVKITPRO)/libctru/include -I$(DEVKITPRO)/portlibs/3ds/include \
          -Isource -Ignuboy -include source/compat.h -Wno-error=implicit-function-declaration \
          -D_GNU_SOURCE -DIS_LITTLE_ENDIAN -fno-strict-aliasing \
          -Wno-error=int-conversion -Wno-error=incompatible-pointer-types -Wno-error=implicit-int

LDFLAGS := -specs=3dsx.specs -g $(ARCH) -Wl,--gc-sections \
          -L$(DEVKITPRO)/libctru/lib -L$(DEVKITPRO)/portlibs/3ds/lib \
          -lcitro2d -lcitro3d -lctru -lm

GNUBOY := lcd refresh lcdc palette cpu mem rtc hw sound loader save debug \
          rccmds rcvars rcfile rckeys exports split path inflate miniz_tinfl events keytable fastmem
XZ     := xz_crc32 xz_crc64 xz_dec_lzma2 xz_dec_stream xz_dec_bcj

SRC := source/main.c source/ages.c source/emu_gnuboy.c \
       $(addprefix gnuboy/,$(addsuffix .c,$(GNUBOY))) \
       $(addprefix gnuboy/xz/,$(addsuffix .c,$(XZ)))
OBJ := $(patsubst %.c,$(BUILD)/%.o,$(SRC))

all: $(TARGET).3dsx

$(TARGET).3dsx: $(TARGET).elf
	$(3DSXTOOL) $< $@

$(TARGET).elf: $(OBJ)
	$(CC) $(OBJ) $(LDFLAGS) -o $@

$(BUILD)/%.o: %.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

clean:
	rm -rf $(BUILD) $(TARGET).elf $(TARGET).3dsx

.PHONY: all clean
