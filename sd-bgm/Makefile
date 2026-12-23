# SD Background Music (WUPS plugin) -> sd_background_music.wps
#
# Plays the music files on your SD card (MP3, FLAC, WAV, OGG) through the AudioBridge module while another game runs. It has no
# server, network or FFmpeg code: the four small decoders in vendor/ (dr_mp3, dr_flac, dr_wav, stb_vorbis) are compiled in.
#
#   make                      builds the plugin (links the local ../audiobridge/sdk/libaudiobridge.a) and regenerates HELP.md
#   make help                 only regenerates HELP.md
#   make test                 runs the tests on the PC (needs g++; most also need ffmpeg to make their test files)
#   make BGM_NO_UI=1          builds without the settings menu (edit sdbgm_plugin.json by hand instead)
#   make SDROOT=\"/vol/external01\"   if your plugin sandbox mounts the SD card without the "fs:" prefix
#
# VERIFY: the WUPS flags follow wiiu-env/WiiUPluginSystem's example plugin Makefile. Compare it if linking fails.
.SUFFIXES:
# Host-only targets must remain usable without a devkitPro installation.
HOST_ONLY_GOALS := clean help test
ifeq ($(strip $(MAKECMDGOALS)),)
NEEDS_WIIU_TOOLCHAIN := yes
else ifneq ($(strip $(filter-out $(HOST_ONLY_GOALS),$(MAKECMDGOALS))),)
NEEDS_WIIU_TOOLCHAIN := yes
else
NEEDS_WIIU_TOOLCHAIN :=
endif
ifeq ($(NEEDS_WIIU_TOOLCHAIN),yes)
ifeq ($(strip $(DEVKITPRO)),)
$(error "Please set DEVKITPRO in your environment. export DEVKITPRO=/opt/devkitpro")
endif
DEVKITPPC ?= $(DEVKITPRO)/devkitPPC
export DEVKITPPC
# wups_rules (installed with WUPS) provides WUPSSPECS and the "%.wps: %.elf" conversion, and includes wut_rules.
include $(DEVKITPRO)/wups/share/wups_rules
endif
CC  := $(DEVKITPPC)/bin/powerpc-eabi-gcc
CXX := $(DEVKITPPC)/bin/powerpc-eabi-g++
WUT_ROOT  := $(DEVKITPRO)/wut
WUMS_ROOT := $(DEVKITPRO)/wums
WUPS_ROOT := $(DEVKITPRO)/wups
PORTLIBS_WIIU := $(DEVKITPRO)/portlibs/wiiu
PORTLIBS_PPC := $(DEVKITPRO)/portlibs/ppc
AB := ../audiobridge

TARGET := sd_background_music
BUILD  := build
MACHDEP ?= -DESPRESSO -mcpu=750 -meabi -mhard-float

PLUGIN_SRC := src/main.cpp src/bgm_player.cpp src/bgm_core.cpp src/bgm_config.cpp src/bgm_favorites.cpp src/bgm_plays.cpp \
              src/bgm_scan.cpp src/bgm_audiofile.cpp
ifndef BGM_NO_UI
PLUGIN_SRC += src/bgm_ui.cpp src/bgm_picker_ui.cpp src/bgm_player_ui.cpp src/bgm_shortcuts_ui.cpp src/bgm_library.cpp
endif
VENDOR_C := vendor/cJSON.c vendor/stb_vorbis.c

OBJS := $(addprefix $(BUILD)/,$(addsuffix .o,$(subst /,_,$(PLUGIN_SRC) $(VENDOR_C))))

# AB_SDLOG_DIR: the plugin's log lives with its other files (the shared AudioBridge module logs to its own folder).
DEFS := -D__WIIU__ -D__WUT__ -D__WUPS__ '-DAB_SDLOG_DIR="fs:/vol/external01/wiiu/apps/sdbgm"'
ifdef BGM_NO_UI
DEFS += -DBGM_NO_UI
endif
ifdef SDROOT
DEFS += -DBGM_SD_ROOT=$(SDROOT)
endif
INCLUDE := -Isrc -I. -Ivendor -I$(AB)/include -I$(WUPS_ROOT)/include -I$(WUT_ROOT)/include -I$(WUMS_ROOT)/include -I$(PORTLIBS_WIIU)/include -I$(PORTLIBS_PPC)/include
CFLAGS   := -g -Wall -O2 -ffunction-sections -fdata-sections $(MACHDEP) $(INCLUDE) $(DEFS)
CXXFLAGS := $(CFLAGS) -std=c++20
# cJSON only reads and writes small settings files: smaller beats faster. (stb_vorbis decodes audio and stays at -O2.)
vendor_cJSON.c_FLAGS := -Os -fno-asynchronous-unwind-tables
LDFLAGS  := -g $(MACHDEP) $(RPXSPECS) $(WUPSSPECS) -Wl,-Map,$(BUILD)/$(TARGET).map -Wl,--gc-sections
LIBDIRS  := -L$(PORTLIBS_WIIU)/lib -L$(PORTLIBS_PPC)/lib -L$(AB)/sdk -L$(WUPS_ROOT)/lib -L$(WUT_ROOT)/lib -L$(WUMS_ROOT)/lib
LIBS     := -laudiobridge -lnotifications -lwups -lwut

# HELP.md: the help text (src/bgm_help.h) as a Markdown file for the repository. Made with the PC's own compiler on every
# build (the menu has no help screen: it would not fit in the Aroma menu's memory). If there is no PC compiler this only
# prints a note: it can never break the plugin build.
HOSTCXX ?= g++
HELP_MD := HELP.md
all: $(TARGET).wps $(HELP_MD)
help: $(HELP_MD)
$(HELP_MD): tools/gen_help.cpp src/bgm_help.h src/bgm_shortcuts.h src/bgm_config.h | $(BUILD)
	@$(HOSTCXX) -std=c++17 -Isrc tools/gen_help.cpp -o $(BUILD)/gen_help && $(BUILD)/gen_help $@ && echo "wrote $@" || echo "note: $@ was not generated (no PC compiler: set HOSTCXX=...)"

# The tests run on the PC, not the Wii U: see tests/run_tests.sh
test:
	@tests/run_tests.sh

define cxxrule
$(BUILD)/$(subst /,_,$(1)).o: $(1) | $(BUILD)
	$(CXX) $(CXXFLAGS) -c $$< -o $$@
endef
define crule
$(BUILD)/$(subst /,_,$(1)).o: $(1) | $(BUILD)
	$(CC) $(CFLAGS) $($(subst /,_,$(1))_FLAGS) -c $$< -o $$@
endef
$(BUILD):
	@mkdir -p $@
$(foreach f,$(PLUGIN_SRC),$(eval $(call cxxrule,$(f))))
$(foreach f,$(VENDOR_C),$(eval $(call crule,$(f))))
$(TARGET).elf: $(OBJS)
	$(CXX) $(OBJS) $(LDFLAGS) $(LIBDIRS) $(LIBS) -o $@
clean:
	rm -rf $(BUILD) $(TARGET).wps $(TARGET).elf
.PHONY: all clean help test
