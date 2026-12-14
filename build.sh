#!/bin/sh
# Usage (from PowerShell, Git Bash or a macOS/Linux shell):  sh build.sh [make targets]   e.g.  sh build.sh devinstall
#   sh build.sh devrack: install into a separate Rack profile (Rack2-dev beside your Rack user folder) and start Rack on it.
case "$(uname -s)" in
MINGW*|MSYS*|CYGWIN*)
	# Runs make inside the MSYS2 MinGW64 environment that Rack plugins require on Windows.
	HERE="$(cd "$(dirname "$0")" && pwd -W 2>/dev/null || pwd)"
	RUD="$(cygpath -m "$LOCALAPPDATA")/Rack2"
	MSYSTEM=MINGW64 /c/msys64/usr/bin/bash.exe -lc "cd \"\$(cygpath -u '$HERE')\" && make -j8 RACK_USER_DIR='$RUD' $*"
	;;
*)
	cd "$(dirname "$0")" && exec make -j8 "$@"
	;;
esac
