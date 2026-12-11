# Oracle of Ages dual-screen player (3DS homebrew)
# Needs: devkitARM, libctru, citro2d/citro3d (devkitPro 3ds-dev), and a SameBoy checkout.
#   git clone https://github.com/LIJI32/SameBoy sameboy
# Then:  make

ifeq ($(strip $(DEVKITARM)),)
$(error Set DEVKITARM, e.g. export DEVKITARM=/opt/devkitpro/devkitARM)
endif
DEVKITPRO ?= /opt/devkitpro

TARGET := oracle_dual
SB     ?= sameboy
BUILD  := build

CC      := $(DEVKITARM)/bin/arm-none-eabi-gcc
3DSXTOOL:= $(DEVKITPRO)/tools/bin/3dsxtool

ARCH   := -march=armv6k -mtune=mpcore -mfloat-abi=hard -mtp=soft
CFLAGS := -O3 -DNDEBUG -Wall -std=gnu11 $(ARCH) -D__3DS__ -ffunction-sections \
          -I$(DEVKITPRO)/libctru/include -I$(DEVKITPRO)/portlibs/3ds/include \
          -I$(SB) -Isource -include source/compat.h -Wno-error=implicit-function-declaration \
          -DGB_INTERNAL -D_GNU_SOURCE -DGB_DISABLE_DEBUGGER -DGB_DISABLE_REWIND -DGB_DISABLE_CHEATS -DGB_DISABLE_TIMEKEEPING \
          -DGB_VERSION=\"3ds\" -DGB_COPYRIGHT_YEAR=\"2026\" \
             
LDFLAGS := -specs=3dsx.specs -g $(ARCH) -Wl,--gc-sections \
          -L$(DEVKITPRO)/libctru/lib -L$(DEVKITPRO)/portlibs/3ds/lib \
          -lcitro2d -lcitro3d -lctru -lm

SRC := source/main.c source/ages.c source/emu_sameboy.c $(wildcard $(SB)/Core/*.c)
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
