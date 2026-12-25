#!/usr/bin/env bash
# Build this checkout and run the private PipeWire checks without installing it.
set -euo pipefail
cd "$(dirname "$0")/../.."
if (( EUID == 0 )); then echo "Run this as your regular desktop user"; exit 1; fi
for tool in meson ninja dbus-run-session python3 pipewire wireplumber pw-play pw-cli pw-dump pw-link pw-top pw-metadata pipewire-pulse paplay; do
    command -v "$tool" >/dev/null || { echo "Missing $tool"; exit 1; }
done
python3 -c 'import numpy'
log=$(mktemp "$HOME/eightbus-pipewire-XXXXXX.log")
echo "Writing results to $log"
exec > >(tee "$log") 2>&1
scratch=$(mktemp -d)
trap 'rm -rf -- "$scratch"' EXIT
export EIGHTBUS_BUILD="$scratch/build" PYTHONUNBUFFERED=1
unset PW_PREFIX PYTHONOPTIMIZE
meson setup "$EIGHTBUS_BUILD" --buildtype=release
ninja -C "$EIGHTBUS_BUILD" -j4 eightbusd eightbusctl eightbus window-test apps-window-test midi-source fake-portal tap tonegen
"$EIGHTBUS_BUILD/eightbusd" --version
failed=0
check_test() {
    echo "Running $*"
    if ! python3 "tests/integration/$1" "${@:2}"; then
        echo "Failed $*"
        failed=1
    fi
}
check_test protocol.py
check_test app_profiles.py
check_test diagnostics.py
check_test routing.py
check_test apps.py
check_test window.py
check_test apps_window.py
check_test extras.py
check_test soak.py 120 128 mic
check_test soak.py 600 256 busy
echo "Test exit status $failed"
exit "$failed"
