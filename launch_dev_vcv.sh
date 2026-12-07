#!/bin/sh
# Start VCV Rack on the dev profile (%LOCALAPPDATA%/Rack2-dev) without building or installing.
# Usage: sh launch_dev_vcv.sh   (sh build.sh devrack also builds and installs first)
RACK_APP_DIR="C:/Program Files/VCV/Rack2Free"
RACK_DEV_DIR="$(cygpath -w "$LOCALAPPDATA")\\Rack2-dev"
powershell.exe -NoProfile -Command "Start-Process -FilePath '$RACK_APP_DIR/Rack.exe' -WorkingDirectory '$RACK_APP_DIR' -ArgumentList '-u','\"$RACK_DEV_DIR\"'"
