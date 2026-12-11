# Native 3DS Homebrew frontend; the same portable core is built on all targets.
ifeq ($(strip $(DEVKITPRO)),)
$(error DEVKITPRO must point to your devkitPro installation)
endif
DEVKITARM ?= $(DEVKITPRO)/devkitARM
CTRULIB ?= $(DEVKITPRO)/libctru
CXX := $(DEVKITARM)/bin/arm-none-eabi-g++
THREEDSXTOOL := $(DEVKITPRO)/tools/bin/3dsxtool

TARGET := PokewalkerX
BUILD := build
CORE := ../../core
CONTENT := ../../content/hgss
DEMO ?= 1
ARCH := -march=armv6k -mtune=mpcore -mfloat-abi=hard -mtp=soft
CXXFLAGS := -std=gnu++17 -O2 -g -Wall -Wextra -mword-relocations -ffunction-sections -fdata-sections -fno-exceptions -fno-rtti $(ARCH) -D__3DS__ -DPWX_WITH_HGSS_DEMO=$(DEMO) -I$(CORE)/include -I$(CONTENT)/include -I$(CTRULIB)/include
LDFLAGS := -specs=3dsx.specs $(ARCH) -Wl,--gc-sections -L$(CTRULIB)/lib
OBJECTS := $(BUILD)/main.o $(BUILD)/framebuffer.o $(BUILD)/walker.o $(BUILD)/walk_state.o $(BUILD)/demo_assets.o $(BUILD)/dowsing.o $(BUILD)/dowsing_view.o $(BUILD)/route.o $(BUILD)/inventory.o $(BUILD)/checkpoint.o $(BUILD)/session.o $(BUILD)/local_profile.o $(BUILD)/encounter.o $(BUILD)/radar.o $(BUILD)/battle.o $(BUILD)/radar_view.o
ifeq ($(DEMO),1)
OBJECTS += $(BUILD)/refreshing_field.o $(BUILD)/courses.o
endif

.PHONY: all clean
all: $(TARGET).3dsx
$(BUILD):
	mkdir -p $@
$(BUILD)/main.o: main.cpp | $(BUILD)
	$(CXX) $(CXXFLAGS) -MMD -MP -c $< -o $@
$(BUILD)/%.o: $(CORE)/src/%.cpp | $(BUILD)
	$(CXX) $(CXXFLAGS) -MMD -MP -c $< -o $@
$(BUILD)/refreshing_field.o: $(CONTENT)/src/refreshing_field.cpp | $(BUILD)
	$(CXX) $(CXXFLAGS) -MMD -MP -c $< -o $@
$(BUILD)/local_profile.o: ../common/local_profile.cpp | $(BUILD)
	$(CXX) $(CXXFLAGS) -MMD -MP -c $< -o $@
$(BUILD)/courses.o: $(CONTENT)/src/courses.cpp | $(BUILD)
	$(CXX) $(CXXFLAGS) -MMD -MP -c $< -o $@
$(TARGET).elf: $(OBJECTS)
	$(CXX) $(LDFLAGS) -o $@ $^ -lctru -lm
$(TARGET).3dsx: $(TARGET).elf
	$(THREEDSXTOOL) $< $@
clean:
	rm -rf $(BUILD) $(TARGET).elf $(TARGET).3dsx
-include $(OBJECTS:.o=.d)
