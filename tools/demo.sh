#!/usr/bin/env bash
# Build XTXOS, boot it headless, walk through the UI and save screenshots.
set -euo pipefail

cd "$(dirname "$0")/.."
ROOT="$(pwd)"
SHOTS="$ROOT/shots"
SOCK="$ROOT/build/mon.sock"
mkdir -p "$SHOTS"
make

qemu-system-i386 -m 256M -vga std -machine pc \
  -drive file="$ROOT/build/xtxos.img",format=raw,if=ide \
  -display none -monitor "unix:$SOCK,server=on,wait=off" \
  -serial "file:$SHOTS/demo-serial.log" &
QEMU_PID=$!
cleanup() {
  kill "$QEMU_PID" 2>/dev/null || true
  wait "$QEMU_PID" 2>/dev/null || true
}
trap cleanup EXIT

qmon() { python3 tools/qmon.py "$SOCK" "$@" >/dev/null 2>&1; }
shot() {
  qmon "screendump $SHOTS/$1.ppm"
  convert "$SHOTS/$1.ppm" "$SHOTS/$1.png"
  rm -f "$SHOTS/$1.ppm"
}

for _ in $(seq 1 40); do
  [ -S "$SOCK" ] && break
  sleep 0.25
done
sleep 2

shot console
qmon "sendkey p" "sendkey k" "sendkey g" "sendkey spc" \
     "sendkey i" "sendkey n" "sendkey s" "sendkey t" "sendkey a" "sendkey l" "sendkey l" "sendkey spc" \
     "sendkey f" "sendkey i" "sendkey r" "sendkey e" "sendkey f" "sendkey o" "sendkey x" "sendkey ret"
sleep 2
qmon "sendkey g" "sendkey u" "sendkey i" "sendkey ret"
sleep 3
shot desktop
qmon "sendkey ctrl-alt-p"
sleep 2
shot packages
qmon "sendkey ctrl-alt-q" "sendkey ctrl-alt-b"
sleep 2
shot browser
qmon "sendkey ctrl-alt-q"
qmon "sendkey ctrl-alt-f"
sleep 2
shot files
qmon "sendkey ctrl-alt-q" "sendkey ctrl-alt-t"
sleep 2
qmon "sendkey h" "sendkey e" "sendkey l" "sendkey p" "sendkey ret"
sleep 2
shot terminal
qmon "sendkey ctrl-alt-q" "sendkey ctrl-alt-c"
sleep 2
qmon "sendkey 1" "sendkey 2" "sendkey shift-8" "sendkey 3" "sendkey 4" "sendkey ret"
sleep 2
shot calculator
qmon "sendkey ctrl-alt-q" "sendkey ctrl-alt-d" "sendkey ctrl-alt-m"
sleep 3
shot dark-start
qmon "sendkey esc" "sendkey ctrl-alt-z"
sleep 2
shot dark

# retro 95
qmon "sendkey ctrl-alt-d"
sleep 3
shot retro-desktop
qmon "sendkey ctrl-alt-f"
sleep 2
shot retro-files
qmon "sendkey ctrl-alt-q" "sendkey ctrl-alt-t"
sleep 2
qmon "sendkey i" "sendkey n" "sendkey f" "sendkey o" "sendkey ret"
sleep 2
shot retro-terminal
qmon "sendkey ctrl-alt-q" "sendkey ctrl-alt-s"
sleep 2
shot retro-settings
qmon "sendkey ctrl-alt-m"
sleep 2
shot retro-start

echo "screenshots saved to $SHOTS"
