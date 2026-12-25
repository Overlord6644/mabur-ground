#!/bin/bash
# wyvern/build.sh test|vrx   (Linux or WSL)
#   test: maburgs and its tests, on the PC. vrx: maburgs for the Sphere Link.
#   VRXIMG     vrx: the VRX image's build folder (its toolchain and sysroot)
#   WORK       where to build (default ~/mabur-dev), shared with mabur's build.sh
#   MABUR_DIR  mabur's source; default: the commit this repository pins
#   JOBS       compile jobs (default: half the cores)
set -eo pipefail
SRC=$(cd "$(dirname "$0")/.." && pwd); export WORK=${WORK:-$HOME/mabur-dev}
JOBS=${JOBS:-$((($(nproc) + 1) / 2))}
[ -n "$MABUR_DIR" ] || { git -C "$SRC" submodule update -q --init third_party/mabur; MABUR_DIR=$SRC/third_party/mabur; }
cd "$WORK"
[ -e usb/lib/libusb-1.0.a ] && [ -d devourer ] || { echo "run mabur's wyvern/build.sh test first (libusb, devourer)"; exit 1; }
if [ "$1" = vrx ]; then
	VRXIMG=${VRXIMG:-/root/vrximg/src/output/eachine_sphere-link_defconfig}
	export MABUR_BR_HOST=$VRXIMG/host; T=aarch64-none-linux-gnu
	[ -x "$MABUR_BR_HOST/bin/$T-g++" ] || { echo "no VRX toolchain in $MABUR_BR_HOST: set VRXIMG"; exit 1; }
	export PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin:$MABUR_BR_HOST/bin
	if [ ! -e usb-vrx/lib/libusb-1.0.a ]; then
		rm -rf usb-vrx-src; cp -a libusb-1.0.27 usb-vrx-src
		(cd usb-vrx-src && ./configure --host=$T --prefix="$WORK/usb-vrx" --enable-static --disable-shared --disable-udev &&
			make -j"$JOBS" && make install) > usb-vrx.log 2>&1 || { tail -15 usb-vrx.log; exit 1; }
	fi
	export PKG_CONFIG_LIBDIR=$WORK/usb-vrx/lib/pkgconfig CPATH=$WORK/usb-vrx/include
	cmake -S "$SRC" -B b-vrx -DCMAKE_BUILD_TYPE=Release -DDEVOURER_DIR="$WORK/devourer" -DMABUR_DIR="$MABUR_DIR" \
		-DCMAKE_TOOLCHAIN_FILE="$SRC/cmake/aarch64-buildroot.cmake" -DCMAKE_EXE_LINKER_FLAGS="-static-libstdc++ -static-libgcc -L$WORK/usb-vrx/lib" \
		-DGROUND_BUILD_TESTS=OFF -DBUILD_SHARED_LIBS=OFF > b-vrx.cfg.log 2>&1 || { tail -15 b-vrx.cfg.log; exit 1; }
	cmake --build b-vrx -j"$JOBS" --target maburgs > b-vrx.log 2>&1 || { grep -E 'error|Error' b-vrx.log | head -20; exit 1; }
	mkdir -p out; "$T-strip" b-vrx/gs/maburgs -o out/maburgs
	ls -l out/maburgs; "$T-readelf" -d out/maburgs | grep NEEDED; exit 0
fi
[ "$1" = test ] || { echo "usage: $0 test|vrx"; exit 1; }
export PKG_CONFIG_PATH=$WORK/usb/lib/pkgconfig CPATH=$WORK/usb/include
cmake -S "$SRC" -B b-gnd -DCMAKE_BUILD_TYPE=Release -DDEVOURER_DIR="$WORK/devourer" -DMABUR_DIR="$MABUR_DIR" > b-gnd.cfg.log 2>&1 || { tail -15 b-gnd.cfg.log; exit 1; }
cmake --build b-gnd -j"$JOBS" > b-gnd.log 2>&1 || { grep -E 'error|Error' b-gnd.log | head -20; exit 1; }
# Two tests need what a plain PC may lack; say so instead of failing on them.
skip='^$'
command -v nix-shell > /dev/null || { skip="$skip|player_e2e"; echo "NOT TESTED: player_e2e (needs nix-shell; maburplay, which we do not use)"; }
[ "$(id -u)" != 0 ] || { skip="$skip|test_debug_session"; echo "NOT TESTED: test_debug_session (fails as root: it needs a folder it cannot create)"; }
ctest --test-dir b-gnd -j"$JOBS" --output-on-failure -R 'test_|gs_e2e|gs_au_e2e|player_e2e|web_au_parity' -E "$skip" | tail -25
