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

# Copy the unpacked plugin straight into Rack's user plugin folder (Rack must be closed).
devinstall: all
	mkdir -p "$(PLUGINS_DIR)/$(SLUG)"
	cp -r $(TARGET) plugin.json res "$(PLUGINS_DIR)/$(SLUG)/"

# A second Rack profile for trying unreleased modules: its own user folder with no VCV account logged in, so the Library
# whitelist sync can't hide them. Installs there, then starts Rack detached (close that Rack before running this again:
# Windows locks plugin.dll while it is loaded). Its log is $(RACK_DEV_DIR)/log.txt.
RACK_DEV_DIR ?= $(RACK_USER_DIR)-dev
RACK_APP_DIR ?= C:/Program Files/VCV/Rack2Free

devrack: all
	mkdir -p "$(RACK_DEV_DIR)/plugins-win-x64/$(SLUG)"
	cp -r $(TARGET) plugin.json res "$(RACK_DEV_DIR)/plugins-win-x64/$(SLUG)/"
	powershell.exe -NoProfile -Command "Start-Process -FilePath '$(RACK_APP_DIR)/Rack.exe' -WorkingDirectory '$(RACK_APP_DIR)' -ArgumentList '-u','\"$$(cygpath -w '$(RACK_DEV_DIR)')\"'"

test:
	sh tests/run.sh

.PHONY: devinstall devrack test
