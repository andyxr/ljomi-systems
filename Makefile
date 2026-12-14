RACK_DIR ?= dep/Rack-SDK

FLAGS += -Isrc
CFLAGS +=
CXXFLAGS +=
LDFLAGS +=

# One folder per module under src/, shared code in src/common.
SOURCES += $(wildcard src/*.cpp src/*/*.cpp)

DISTRIBUTABLES += res
DISTRIBUTABLES += $(wildcard LICENSE*)

include $(RACK_DIR)/plugin.mk

# Apple Silicon Macs start at macOS 11; the SDK's 10.9 target makes current Xcode warn in every file.
ifdef ARCH_MAC
ifdef ARCH_ARM64
MAC_SDK_FLAGS := -mmacosx-version-min=11.0
endif
endif

# Copy the unpacked plugin straight into Rack's user plugin folder (Rack must be closed).
devinstall: all
	mkdir -p "$(PLUGINS_DIR)/$(SLUG)"
	cp -r $(TARGET) plugin.json res "$(PLUGINS_DIR)/$(SLUG)/"

# A second Rack profile for trying unreleased modules: its own user folder with no VCV account logged in, so the Library
# whitelist sync can't hide them. Installs there, then starts Rack detached (close that Rack before running this again:
# Windows locks plugin.dll while it is loaded). Its log is $(RACK_DEV_DIR)/log.txt.
RACK_DEV_DIR ?= $(RACK_USER_DIR)-dev
RACK_DEV_PLUGINS_DIR := $(RACK_DEV_DIR)/plugins-$(ARCH_OS)-$(ARCH_CPU)
ifdef ARCH_WIN
RACK_APP_DIR ?= C:/Program Files/VCV/Rack2Free
endif

devrack: all
	mkdir -p "$(RACK_DEV_PLUGINS_DIR)/$(SLUG)"
	cp -r $(TARGET) plugin.json res "$(RACK_DEV_PLUGINS_DIR)/$(SLUG)/"
ifdef ARCH_WIN
	powershell.exe -NoProfile -Command "Start-Process -FilePath '$(RACK_APP_DIR)/Rack.exe' -WorkingDirectory '$(RACK_APP_DIR)' -ArgumentList '-u','\"$$(cygpath -w '$(RACK_DEV_DIR)')\"'"
else
	sh launch_dev_vcv.sh "$(RACK_DEV_DIR)"
endif

test:
	sh tests/run.sh

.PHONY: devinstall devrack test
