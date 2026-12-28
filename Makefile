# Makefile for Chrono Trigger GBA port (devkitARM + libtonc)
DEVKITPRO ?= /d/devkitPro
DEVKITARM ?= $(DEVKITPRO)/devkitARM
LIBTONC   ?= $(DEVKITPRO)/libtonc

PREFIX  := $(DEVKITARM)/bin/arm-none-eabi-
CC      := $(PREFIX)gcc
OBJCOPY := $(PREFIX)objcopy
SIZE    := $(PREFIX)size

CT_SRC  := ../ct/src
TARGET  := ct_gba_allmaps
BUILD   := build

OBJS := \
	$(BUILD)/crt_main.o \
	$(BUILD)/gba_state.o \
	$(BUILD)/gba_save.o \
	$(BUILD)/gba_video.o \
	$(BUILD)/gba_input.o \
	$(BUILD)/gba_data.o \
	$(BUILD)/gba_ui.o \
	$(BUILD)/gba_sound_tables.o \
	$(BUILD)/gba_music.o \
	$(BUILD)/title_assets.o \
	$(BUILD)/title_logo.o \
	$(BUILD)/sound_rom.o \
	$(BUILD)/party_rom.o \
	$(BUILD)/enemies_rom.o \
	$(BUILD)/world_rom.o \
	$(BUILD)/world_tables.o \
	$(BUILD)/gba_field_rom.o \
	$(BUILD)/gba_picture.o \
	$(BUILD)/gba_core_bridge.o \
	$(BUILD)/eras_rom.o \
	$(BUILD)/eras_tables.o \
	$(BUILD)/ct_flow.o \
	$(BUILD)/ct_game.o \
	$(BUILD)/gba_data_pack.o \
	$(BUILD)/gba_data_index.o \
	$(BUILD)/gba_datapack_rom.o \
	$(BUILD)/data_field_places.o \
	$(BUILD)/data_field_scripts.o \
	$(BUILD)/data_field_figures.o \
	$(BUILD)/data_field_numbers.o \
	$(BUILD)/data_field_moving.o \
	$(BUILD)/data_field_screen.o \
	$(BUILD)/data_world_map.o \
	$(BUILD)/data_world_figures.o \
	$(BUILD)/data_world_script.o \
	$(BUILD)/data_world_dial.o \
	$(BUILD)/data_menu_lists.o \
	$(BUILD)/data_menu_pictures.o \
	$(BUILD)/data_menu_screens.o \
	$(BUILD)/data_text.o \
	$(BUILD)/data_items.o \
	$(BUILD)/data_battle_enemies.o \
	$(BUILD)/data_battle_attacks.o \
	$(BUILD)/data_battle_party.o

ARCH    := -mthumb -mthumb-interwork
CFLAGS  := $(ARCH) -mcpu=arm7tdmi -mtune=arm7tdmi -O2 -Wall -Wextra -std=gnu11 \
           -ffunction-sections -fdata-sections \
           -Iinclude -Isrc -I$(BUILD)/sound -I$(BUILD)/field -I$(BUILD)/world -I$(BUILD)/eras -I$(CT_SRC) -I$(LIBTONC)/include
LDFLAGS := $(ARCH) -specs=gba_ct.specs -L$(LIBTONC)/lib -ltonc \
           -Wl,-Map,$(BUILD)/$(TARGET).map -Wl,--gc-sections

.PHONY: all assets clean size

all: $(BUILD)/$(TARGET).gba size

assets:
	python tools/convert_gba.py
	python tools/convert_gba_sound.py
	python tools/convert_gba_field.py
	python tools/convert_gba_crono.py
	python tools/convert_gba_world.py

$(BUILD):
	mkdir -p $(BUILD)

$(BUILD)/%.o: src/%.c include/gba_platform.h | $(BUILD)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/%.o: src/%.S | $(BUILD)
	$(CC) -c $< -o $@

$(BUILD)/ct_flow.o: $(CT_SRC)/system/flow.c include/system/state.h | $(BUILD)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/ct_game.o: $(CT_SRC)/system/game.c include/system/state.h | $(BUILD)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/data_%.o: $(CT_SRC)/data/%_tables.c $(CT_SRC)/data/data.h | $(BUILD)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/$(TARGET).elf: $(OBJS)
	$(CC) $(OBJS) $(LDFLAGS) -o $@

$(BUILD)/$(TARGET).gba: $(BUILD)/$(TARGET).elf
	$(OBJCOPY) -O binary $< $@

size: $(BUILD)/$(TARGET).elf
	$(SIZE) -A $<

clean:
	rm -rf $(BUILD)
