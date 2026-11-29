#!/usr/bin/env bash
# Use a real window manager so JUCE can resolve WM_PROTOCOLS atoms.
set -euo pipefail
binary=$(realpath "$1")
output=$(realpath -m "$2")
mkdir -p "$output"
script=$(realpath "$(dirname "$0")/linux_desktop_qa.py")
xvfb-run -a -s '-screen 0 1600x1000x24 -dpi 96' bash -c '
set -euo pipefail
openbox > "$2/openbox.log" 2>&1 &
wm=$!; trap "kill $wm 2>/dev/null || true" EXIT
for i in $(seq 1 50); do
  if xprop -root _NET_SUPPORTING_WM_CHECK 2>/dev/null | grep -q "window id"; then break; fi
  sleep .1
done
xprop -root _NET_SUPPORTING_WM_CHECK | grep "window id"
python "$3" "$1" "$2"
' bash "$binary" "$output" "$script"
