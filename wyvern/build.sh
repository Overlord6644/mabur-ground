#!/bin/bash
# wyvern/build.sh test   (Linux or WSL): maburgs and its tests, on the PC.
#   WORK       where to build (default ~/mabur-dev), shared with mabur's build.sh
#   MABUR_DIR  mabur's source; default: the commit this repository pins
#   JOBS       compile jobs (default: half the cores)
set -eo pipefail
SRC=$(cd "$(dirname "$0")/.." && pwd); export WORK=${WORK:-$HOME/mabur-dev}
JOBS=${JOBS:-$((($(nproc) + 1) / 2))}
[ -n "$MABUR_DIR" ] || { git -C "$SRC" submodule update -q --init third_party/mabur; MABUR_DIR=$SRC/third_party/mabur; }
cd "$WORK"
[ -e usb/lib/libusb-1.0.a ] && [ -d devourer ] || { echo "run mabur's wyvern/build.sh test first (libusb, devourer)"; exit 1; }
[ "$1" = test ] || { echo "usage: $0 test"; exit 1; }
export PKG_CONFIG_PATH=$WORK/usb/lib/pkgconfig CPATH=$WORK/usb/include
cmake -S "$SRC" -B b-gnd -DCMAKE_BUILD_TYPE=Release -DDEVOURER_DIR="$WORK/devourer" -DMABUR_DIR="$MABUR_DIR" > b-gnd.cfg.log 2>&1 || { tail -15 b-gnd.cfg.log; exit 1; }
cmake --build b-gnd -j"$JOBS" > b-gnd.log 2>&1 || { grep -E 'error|Error' b-gnd.log | head -20; exit 1; }
# Two tests need what a plain PC may lack; say so instead of failing on them.
skip='^$'
command -v nix-shell > /dev/null || { skip="$skip|player_e2e"; echo "NOT TESTED: player_e2e (needs nix-shell; maburplay, which we do not use)"; }
[ "$(id -u)" != 0 ] || { skip="$skip|test_debug_session"; echo "NOT TESTED: test_debug_session (fails as root: it needs a folder it cannot create)"; }
ctest --test-dir b-gnd -j"$JOBS" --output-on-failure -R 'test_|gs_e2e|gs_au_e2e|player_e2e|web_au_parity' -E "$skip" | tail -25
