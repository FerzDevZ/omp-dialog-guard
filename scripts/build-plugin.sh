#!/usr/bin/env bash
# Builds the legacy SA-MP plugin (i386) that open.mp 1.6.7.3218 loads from
# plugins/. The deployed server is a 32-bit ELF, so a 64-bit .so is useless:
# -m32 is mandatory, and a missing multilib toolchain is a hard stop (exit 2)
# rather than a confusing linker error.
#
# Fetches the SA-MP plugin SDK and the Pawn compiler headers into .deps/ on
# first run. Usage: ./scripts/build-plugin.sh
set -euo pipefail
cd "$(dirname "$0")/.."

DEPS=.deps
SDK=$DEPS/samp-plugin-sdk
COMPILER=$DEPS/compiler
OUT=build
CXX=${CXX:-g++}

# The 32-bit gate. Compile *and* link, because g++-multilib missing can fail at
# either stage (headers: bits/libc-header-start.h, link: crtbegin.o / -lgcc).
# A -c-only probe would pass on hosts that still cannot link a shared object.
if ! printf '#include <cstdio>\nint main(){return 0;}\n' \
     | "$CXX" -m32 -x c++ - -o /dev/null >/dev/null 2>&1; then
  cat >&2 <<'EOF'
error: the toolchain cannot build 32-bit binaries, but the SA-MP plugin must be i386.
       The probe (`g++ -m32` compile + link) failed: 32-bit headers or libraries
       are missing, so `-m32 -shared` would only produce a linker error.
       Debian/Ubuntu: sudo apt-get install -y g++-multilib
       RHEL/Fedora:   sudo dnf install -y gcc-c++ glibc-devel.i686 libstdc++-devel.i686
       Exit status 2 means "no 32-bit toolchain", not a compilation failure.
EOF
  exit 2
fi

if [ ! -f platforms/samp/plugin.cpp ]; then
  echo "error: platforms/samp/plugin.cpp is missing; nothing to build" >&2
  exit 1
fi

if [ ! -d "$SDK" ]; then
  echo "fetching SA-MP plugin SDK -> $SDK"
  mkdir -p "$DEPS"
  git clone -q --depth 1 https://github.com/AmyrAhmady/samp-plugin-sdk.git "$SDK"
fi

if [ ! -d "$COMPILER" ]; then
  echo "fetching Pawn compiler sources -> $COMPILER"
  mkdir -p "$DEPS"
  git clone -q --depth 1 https://github.com/openmultiplayer/compiler.git "$COMPILER"
fi

# amx.h pulls <sclinux.h>, which pulls "getch.h" from source/linux.
for header in "$SDK/plugin.h" "$SDK/amx/amx.h" "$COMPILER/source/linux/sclinux.h"; do
  if [ ! -f "$header" ]; then
    echo "error: expected header missing: $header" >&2
    exit 1
  fi
done

mkdir -p "$OUT"

# src/core holds every rule; platforms/samp/plugin.cpp is the only file that
# sees the SA-MP SDK. -Wno-attributes: amx.h marks char arrays packed.
echo "compiling $OUT/DialogGuard.so (i386)"
"$CXX" -m32 -shared -fPIC -DLINUX -std=c++17 -O2 \
  -Wall -Wextra -Wpedantic -Wno-attributes \
  -Iinclude -I"$SDK" -I"$COMPILER/source/linux" \
  platforms/samp/plugin.cpp src/core/guard.cpp "$SDK/amxplugin.cpp" \
  -o "$OUT/DialogGuard.so"

if ! file "$OUT/DialogGuard.so" | grep -qE '80386|i386'; then
  echo "error: expected an i386 shared object, got: $(file -b "$OUT/DialogGuard.so")" >&2
  exit 1
fi

# The file check proves the ELF class; this proves the entry points are there.
for symbol in Supports Load AmxLoad; do
  if ! nm -D "$OUT/DialogGuard.so" | grep -qw "$symbol"; then
    echo "error: $OUT/DialogGuard.so does not export $symbol" >&2
    exit 1
  fi
done

echo "ok: $(file -b "$OUT/DialogGuard.so")"
