#!/bin/sh
# Start VCV Rack on the dev profile (Rack2-dev beside your Rack user folder) without building or installing.
# Usage: sh launch_dev_vcv.sh [dev profile folder]   (sh build.sh devrack also builds and installs first)
case "$(uname -s)" in
MINGW*|MSYS*|CYGWIN*)
	RACK_APP_DIR="${RACK_APP_DIR:-C:/Program Files/VCV/Rack2Free}"
	RACK_DEV_DIR="$(cygpath -w "${1:-$LOCALAPPDATA\\Rack2-dev}")"
	powershell.exe -NoProfile -Command "Start-Process -FilePath '$RACK_APP_DIR/Rack.exe' -WorkingDirectory '$RACK_APP_DIR' -ArgumentList '-u','\"$RACK_DEV_DIR\"'"
	;;
Darwin)
	# RACK_APP_DIR is the .app bundle; Pro is preferred when both are installed.
	for app in "$RACK_APP_DIR" "/Applications/VCV Rack 2 Pro.app" "/Applications/VCV Rack 2 Free.app"; do
		[ -d "$app" ] && break
	done
	[ -d "$app" ] || { echo "VCV Rack 2 not found in /Applications (set RACK_APP_DIR to the .app)" >&2; exit 1; }
	open -n -a "$app" --args -u "${1:-$HOME/Library/Application Support/Rack2-dev}"
	;;
*)
	echo "launch_dev_vcv.sh: start Rack yourself with  Rack -u <dev profile folder>" >&2; exit 1
	;;
esac
