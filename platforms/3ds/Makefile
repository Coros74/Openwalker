# Native 3DS Homebrew frontend; the same portable core is built on all targets.
ifeq ($(strip $(DEVKITPRO)),)
$(error DEVKITPRO must point to your devkitPro installation)
endif
DEVKITARM ?= $(DEVKITPRO)/devkitARM
CTRULIB ?= $(DEVKITPRO)/libctru
PORTLIBS ?= $(DEVKITPRO)/portlibs/3ds
CXX := $(DEVKITARM)/bin/arm-none-eabi-g++
THREEDSXTOOL := $(DEVKITPRO)/tools/bin/3dsxtool
SMDHTOOL := $(DEVKITPRO)/tools/bin/smdhtool
PYTHON ?= python3
MAKEROM ?= makerom
BANNERTOOL ?= bannertool
CTRTOOL ?= ctrtool

TARGET := OpenWalker
BUILD := build
ASSETS := $(BUILD)/packaging
VERSION_MAJOR ?= 0
VERSION_MINOR ?= 1
VERSION_MICRO ?= 0
CORE := ../../core
CONTENT := ../../content/hgss
HOST := ../../host
TRANSPORT := ../../transport
DEMO ?= 1
WIFI_TEST ?= 0
TLS_BUILD ?= ../../build-tls-3ds
CONFIG_STAMP := $(BUILD)/.config
APP_RSF := packaging/app.rsf
ARCH := -march=armv6k -mtune=mpcore -mfloat-abi=hard -mtp=soft
CXXFLAGS := -std=gnu++17 -O2 -g -Wall -Wextra -mword-relocations -ffunction-sections -fdata-sections -fno-exceptions -fno-rtti $(ARCH) -D__3DS__ -DPWX_WITH_HGSS_DEMO=$(DEMO) -DPWX_WITH_WIFI_TEST=$(WIFI_TEST) -I$(CORE)/include -I$(CONTENT)/include -I$(TRANSPORT)/include -I$(CTRULIB)/include -I$(PORTLIBS)/include
LDFLAGS := -specs=3dsx.specs $(ARCH) -Wl,--gc-sections -L$(CTRULIB)/lib -L$(PORTLIBS)/lib
OBJECTS := $(BUILD)/main.o $(BUILD)/native_startup.o $(BUILD)/asset_music.o $(BUILD)/asset_pack.o $(BUILD)/asset_art.o $(BUILD)/asset_import.o $(BUILD)/framebuffer.o $(BUILD)/ui_theme.o $(BUILD)/sound_theme.o $(BUILD)/walker.o $(BUILD)/walk_state.o $(BUILD)/demo_assets.o $(BUILD)/dowsing.o $(BUILD)/dowsing_view.o $(BUILD)/route.o $(BUILD)/inventory.o $(BUILD)/checkpoint.o $(BUILD)/diary.o $(BUILD)/peer.o $(BUILD)/session.o $(BUILD)/local_profile.o $(BUILD)/encounter.o $(BUILD)/radar.o $(BUILD)/battle.o $(BUILD)/radar_view.o $(BUILD)/wifi_network.o $(BUILD)/discovery.o $(BUILD)/lan_udp.o $(BUILD)/endpoint.o $(BUILD)/lan_tcp.o
ifeq ($(DEMO),1)
OBJECTS += $(BUILD)/refreshing_field.o $(BUILD)/courses.o $(BUILD)/save_manager.o $(BUILD)/native_local.o $(BUILD)/save_preview.o $(BUILD)/save_file.o $(BUILD)/save_write_plan.o
endif

ifeq ($(WIFI_TEST),1)
OBJECTS += $(BUILD)/wifi_pilot.o $(BUILD)/native_wireless.o $(BUILD)/native_remote_walker.o $(BUILD)/native_uds.o $(BUILD)/reliable_datagram.o
HOST_TLS_LIBS :=
ifeq ($(DEMO),1)
OBJECTS += $(BUILD)/native_remote_host.o
HOST_TLS_LIBS += $(TLS_BUILD)/libpwx_hgss_handoff.a
endif
HOST_TLS_LIBS += $(TLS_BUILD)/libpwx_stroll_handoff.a
TLS_LIBS := $(HOST_TLS_LIBS) $(TLS_BUILD)/libpwx_secure_link.a \
            $(TLS_BUILD)/mbedtls/library/libmbedtls.a \
            $(TLS_BUILD)/mbedtls/library/libmbedx509.a \
            $(TLS_BUILD)/mbedtls/tf-psa-crypto/core/libtfpsacrypto.a
APP_RSF := $(ASSETS)/wifi.rsf
endif

.PHONY: all cia packages verify-packages clean FORCE
all: $(TARGET).3dsx
cia: $(TARGET).cia
packages: all cia
$(BUILD):
	mkdir -p $@
$(CONFIG_STAMP): FORCE | $(BUILD)
	@printf 'DEMO=%s\nWIFI_TEST=%s\n' "$(DEMO)" "$(WIFI_TEST)" > "$@.tmp"
	@cmp -s "$@.tmp" "$@" || cp "$@.tmp" "$@"
	@rm -f "$@.tmp"
$(BUILD)/native_startup.o: native_startup.cpp | $(BUILD)
	$(CXX) $(CXXFLAGS) -MMD -MP -c $< -o $@
$(BUILD)/native_local.o: native_local.cpp | $(BUILD)
	$(CXX) $(CXXFLAGS) -I$(HOST)/include -MMD -MP -c $< -o $@
$(BUILD)/main.o: main.cpp | $(BUILD)
	$(CXX) $(CXXFLAGS) -I$(HOST)/include -MMD -MP -c $< -o $@
$(BUILD)/%.o: $(CORE)/src/%.cpp | $(BUILD)
	$(CXX) $(CXXFLAGS) -MMD -MP -c $< -o $@
$(BUILD)/asset_%.o: asset_%.cpp | $(BUILD)
	$(CXX) $(CXXFLAGS) -MMD -MP -c $< -o $@
$(BUILD)/save_manager.o: save_manager.cpp | $(BUILD)
	$(CXX) $(CXXFLAGS) -I$(HOST)/include -MMD -MP -c $< -o $@
# The shared HGSS staging/parser uses exceptions for internal validation.
$(BUILD)/save_preview.o: $(HOST)/hgss/save_preview.cpp | $(BUILD)
	$(CXX) $(CXXFLAGS) -fexceptions -I$(HOST)/include -MMD -MP -c $< -o $@
$(BUILD)/save_file.o: $(HOST)/common/save_file.cpp | $(BUILD)
	$(CXX) $(CXXFLAGS) -fexceptions -I$(HOST)/include -MMD -MP -c $< -o $@
$(BUILD)/save_write_plan.o: $(HOST)/common/save_write_plan.cpp | $(BUILD)
	$(CXX) $(CXXFLAGS) -I$(HOST)/include -MMD -MP -c $< -o $@
$(BUILD)/native_uds.o: native_uds.cpp | $(BUILD)
	$(CXX) $(CXXFLAGS) -MMD -MP -c $< -o $@
$(BUILD)/native_wireless.o: native_wireless.cpp | $(BUILD)
	$(CXX) $(CXXFLAGS) -MMD -MP -c $< -o $@
$(BUILD)/native_remote_walker.o: native_remote_walker.cpp | $(BUILD)
	$(CXX) $(CXXFLAGS) -I$(HOST)/include -MMD -MP -c $< -o $@
$(BUILD)/native_remote_host.o: native_remote_host.cpp | $(BUILD)
	$(CXX) $(CXXFLAGS) -I$(HOST)/include -MMD -MP -c $< -o $@
$(BUILD)/wifi_pilot.o: wifi_pilot.cpp | $(BUILD)
	$(CXX) $(CXXFLAGS) -MMD -MP -c $< -o $@
$(BUILD)/wifi_network.o: wifi_network.cpp | $(BUILD)
	$(CXX) $(CXXFLAGS) -MMD -MP -c $< -o $@
$(BUILD)/%.o: $(TRANSPORT)/src/%.cpp | $(BUILD)
	$(CXX) $(CXXFLAGS) -MMD -MP -c $< -o $@
$(BUILD)/refreshing_field.o: $(CONTENT)/src/refreshing_field.cpp | $(BUILD)
	$(CXX) $(CXXFLAGS) -MMD -MP -c $< -o $@
$(BUILD)/local_profile.o: ../common/local_profile.cpp | $(BUILD)
	$(CXX) $(CXXFLAGS) -MMD -MP -c $< -o $@
$(BUILD)/courses.o: $(CONTENT)/src/courses.cpp | $(BUILD)
	$(CXX) $(CXXFLAGS) -MMD -MP -c $< -o $@
$(TARGET).elf: $(OBJECTS) $(TLS_LIBS)
	$(CXX) $(LDFLAGS) -o $@ $(OBJECTS) -Wl,--start-group $(TLS_LIBS) -lminizip -lpng -ljansson -lz -lctru -lm -Wl,--end-group
$(ASSETS)/generated.stamp: ../../tools/generate_3ds_assets.py | $(BUILD)
	$(PYTHON) $< $(ASSETS)
	touch $@
$(TARGET).smdh: $(ASSETS)/generated.stamp
	$(SMDHTOOL) --create "OpenWalker" "Portable walker game" "OpenWalker" $(ASSETS)/icon.png $@
$(ASSETS)/banner.bnr: $(ASSETS)/generated.stamp
	$(BANNERTOOL) makebanner -i $(ASSETS)/banner.png -a $(ASSETS)/banner.wav -o $@
$(TARGET).3dsx: $(TARGET).elf $(TARGET).smdh
	$(THREEDSXTOOL) $< $@ --smdh=$(TARGET).smdh
$(ASSETS)/wifi.rsf: packaging/app.rsf
	mkdir -p $(ASSETS)
	awk '/^   - ptm:u$$/ {print; print "   - soc:U"; print "   - ps:ps"; print "   - ndm:u"; print "   - nwm::UDS"; next} \
	     /^  Dependency:$$/ {print; print "    socket: 0x0004013000002e02"; print "    ps: 0x0004013000003102"; print "    ndm: 0x0004013000002b02"; print "    nwm: 0x0004013000002d02"; next} \
	     {print}' $< > $@
$(TARGET).cia: $(TARGET).elf $(TARGET).smdh $(ASSETS)/banner.bnr $(APP_RSF)
	$(MAKEROM) -f cia -target t -exefslogo -o $@ -elf $(TARGET).elf -rsf $(APP_RSF) -icon $(TARGET).smdh -banner $(ASSETS)/banner.bnr -major $(VERSION_MAJOR) -minor $(VERSION_MINOR) -micro $(VERSION_MICRO)
verify-packages: packages
	$(PYTHON) ../../tools/verify_3ds_packages.py --cia $(TARGET).cia --3dsx $(TARGET).3dsx --icon $(TARGET).smdh --banner $(ASSETS)/banner.bnr
	$(CTRTOOL) -t cia $(TARGET).cia
clean:
	rm -rf $(BUILD) $(TARGET).elf $(TARGET).3dsx $(TARGET).smdh $(TARGET).cia
$(OBJECTS): $(CONFIG_STAMP)
-include $(OBJECTS:.o=.d)
