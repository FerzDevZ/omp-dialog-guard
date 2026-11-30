#!/usr/bin/env bash
# ---------------------------------------------------------------------------
# Real-server smoke test: downloads the official open.mp 1.6.7.3218 i386
# server, loads the built DialogGuard library into it and fails on the ABI
# crash (segfault) the unit tests cannot see.
#
# Why this exists: the load test only calls the component entry point from a
# 64-bit process. open.mp ships a 32-bit binary, so a struct/ABI mismatch
# between our SDK headers and the deployed server shows up as signal 11 on
# component load — never in the unit tests.
#
# Runtime requirements (the server is a 32-bit ELF):
#   sudo dpkg --add-architecture i386
#   sudo apt-get update
#   sudo apt-get install -y libc6:i386 libstdc++6:i386 zlib1g:i386
#   sudo apt-get install -y libatomic1:i386      # 1.6.7 links libatomic
# The i386 loader (/lib/ld-linux.so.2) must exist; the script says so
# explicitly when it is missing instead of failing with "No such file".
# Unresolved shared libraries are reported by name with the package to install.
#
# Build the matching library first (the server is i386):
#   ./scripts/build-openmp.sh --32
#
# Usage:
#   ./scripts/smoke-server.sh [--component|--plugin] [--lib PATH]
#                             [--port N] [--seconds N] [--clean] [--self-test]
#
#   --component   library goes to components/ and is auto-discovered (default)
#   --plugin      library goes to plugins/ and is listed in pawn.legacy_plugins
#   --lib PATH    library to install (default build/DialogGuard.so)
#   --port N      UDP port for the throwaway server (default 7777)
#   --seconds N   how long the server must stay up (default 15)
#   --clean       drop the cached download and previous run output
#   --self-test   exercise the assertion logic on synthetic logs, no download
#   --skip-dep-check  do not abort on unresolved i386 libraries (the run will
#                 then fail at load time; only for hosts with unusual paths)
#
# Pass criteria:
#   * exit status is not 139 (and not any other signal death)
#   * the log has no "Segmentation fault"
#   * the log has "[DialogGuard] loaded" (component)
#     or   "[DialogGuard] plugin loaded" (plugin)
# When the server is still running at the deadline, timeout(1) returns 124 —
# that is the healthy outcome, a crash returns 139.
# ---------------------------------------------------------------------------
set -euo pipefail
cd "$(dirname "$0")/.."

URL=https://github.com/openmultiplayer/open.mp/releases/download/v1.6.7.3218/open.mp-linux-x86.tar.gz
MODE=component
LIB=build/DialogGuard.so
PORT=7777
RUN_SECONDS=15
CLEAN=0
SELF_TEST=0
SKIP_DEP_CHECK=0

usage() { awk 'NR>1 && /^#/ { sub(/^# ?/, ""); if ($0 ~ /^-+$/) next; print; next } NR>1 { exit }' "$0"; }

while [ $# -gt 0 ]; do
  case "$1" in
    --component) MODE=component ;;
    --plugin)    MODE=plugin ;;
    --lib)       LIB=${2:?--lib needs a path}; shift ;;
    --port)      PORT=${2:?--port needs a number}; shift ;;
    --seconds)   RUN_SECONDS=${2:?--seconds needs a number}; shift ;;
    --clean)     CLEAN=1 ;;
    --self-test) SELF_TEST=1 ;;
    --skip-dep-check) SKIP_DEP_CHECK=1 ;;
    -h|--help)   usage; exit 0 ;;
    *) echo "unknown argument: $1 (try --help)" >&2; exit 2 ;;
  esac
  shift
done

WORK=build/smoke
CACHE=$WORK/cache
EXTRACT=$WORK/server
LOG=$WORK/server.log
TARBALL=$CACHE/open.mp-linux-x86.tar.gz

die() { echo "FAIL: $*" >&2; exit 1; }
say() { echo "== $*"; }

# --- assertions ------------------------------------------------------------
# check_run RC LOG WANT -> 0 when the run is healthy, otherwise explains on
# stderr and returns 1. Kept as a function so --self-test can prove it.
check_run() {
  local rc=$1 log=$2 want=$3 sig
  if [ "$rc" -ge 128 ]; then
    sig=$((rc - 128))
    echo "--- last 40 log lines ---" >&2
    tail -n 40 "$log" >&2
    if [ "$sig" = 11 ]; then
      echo "FAIL: server died with SIGSEGV (exit $rc): DialogGuard crashed the server on load" >&2
    else
      echo "FAIL: server died with signal $sig (exit $rc)" >&2
    fi
    return 1
  fi
  if grep -qF 'Segmentation fault' "$log"; then
    echo "--- last 40 log lines ---" >&2
    tail -n 40 "$log" >&2
    echo "FAIL: log contains 'Segmentation fault'" >&2
    return 1
  fi
  if [ "$rc" != 0 ] && [ "$rc" != 124 ]; then
    echo "--- last 40 log lines ---" >&2
    tail -n 40 "$log" >&2
    echo "FAIL: server exited with $rc before the deadline (expected 0 or 124 from timeout)" >&2
    return 1
  fi
  if ! grep -qF "$want" "$log"; then
    echo "--- last 40 log lines ---" >&2
    tail -n 40 "$log" >&2
    echo "FAIL: load line not found in the log: expected '$want'" >&2
    return 1
  fi
  echo "PASS: no segfault, load line present:"
  grep -F "$want" "$log" | head -n 1 | sed 's/^/  /'
  return 0
}

if [ "$SELF_TEST" = 1 ]; then
  T=$(mktemp -d)
  trap 'rm -rf "$T"' EXIT
  fails=0
  printf 'Loading component DialogGuard.so\n[DialogGuard] loaded, max_age=300000 ms, on_reject=log\n' >"$T/ok.log"
  printf '[DialogGuard] plugin loaded\n' >"$T/plugin.log"
  printf '[DialogGuard] loaded\nSegmentation fault (core dumped)\n' >"$T/segv.log"
  printf 'Loading component DialogGuard.so\nsome other output\n' >"$T/noline.log"
  printf 'Loading component DialogGuard.so\n[DialogGuard] loaded\n' >"$T/died.log"

  expect_pass() {
    if check_run "$1" "$2" "$3" >/dev/null 2>&1; then
      echo "ok       $4"
    else
      echo "WRONG    $4 (expected pass)" >&2; fails=1
    fi
  }
  expect_fail() {
    if check_run "$1" "$2" "$3" >/dev/null 2>&1; then
      echo "WRONG    $4 (expected fail)" >&2; fails=1
    else
      echo "ok       $4"
    fi
  }

  expect_pass 124 "$T/ok.log"     '[DialogGuard] loaded'        'healthy component run (exit 124 = still up)'
  expect_pass 0   "$T/ok.log"     '[DialogGuard] loaded'        'healthy component run (clean exit 0)'
  expect_pass 124 "$T/plugin.log" '[DialogGuard] plugin loaded' 'healthy plugin run'
  expect_fail 139 "$T/ok.log"     '[DialogGuard] loaded'        'SIGSEGV exit 139 rejected'
  expect_fail 134 "$T/ok.log"     '[DialogGuard] loaded'        'SIGABRT exit 134 rejected'
  expect_fail 0   "$T/segv.log"   '[DialogGuard] loaded'        '"Segmentation fault" line rejected'
  expect_fail 124 "$T/noline.log" '[DialogGuard] loaded'        'missing load line rejected'
  expect_fail 1   "$T/died.log"   '[DialogGuard] loaded'        'exit 1 before deadline rejected'
  [ "$fails" = 0 ] || exit 1
  echo "self-test: all 8 cases behaved as expected"
  exit 0
fi

# --- preflight -------------------------------------------------------------
[ -f "$LIB" ] || die "library not found: $LIB (run ./scripts/build-openmp.sh --32 first)"

if [ ! -e /lib/ld-linux.so.2 ]; then
  cat >&2 <<EOF
FAIL: the 32-bit ELF loader /lib/ld-linux.so.2 is missing, so the i386
      omp-server in this tarball cannot be executed at all.
      Install the i386 runtime:
        sudo dpkg --add-architecture i386
        sudo apt-get update
        sudo apt-get install -y libc6:i386 libstdc++6:i386 zlib1g:i386 libatomic1:i386
EOF
  exit 2
fi

if file -b "$LIB" | grep -q 'x86-64'; then
  echo "WARN: $LIB is x86-64 but omp-server 1.6.7.3218 is i386; it cannot load." >&2
  echo "      Build the deployed target with: ./scripts/build-openmp.sh --32" >&2
fi

if [ "$CLEAN" = 1 ]; then
  rm -rf "$WORK"
fi
mkdir -p "$CACHE"

# --- download --------------------------------------------------------------
if [ ! -s "$TARBALL" ]; then
  say "downloading open.mp 1.6.7.3218 (i386) -> $TARBALL"
  if command -v curl >/dev/null 2>&1; then
    curl -fL --retry 3 --connect-timeout 15 -sS -o "$TARBALL.part" "$URL" \
      || die "download failed: $URL"
  elif command -v wget >/dev/null 2>&1; then
    wget -q -O "$TARBALL.part" "$URL" || die "download failed: $URL"
  else
    die "neither curl nor wget is installed"
  fi
  mv -f "$TARBALL.part" "$TARBALL"
else
  say "using cached download $TARBALL"
fi
BYTES=$(wc -c <"$TARBALL")
[ "$BYTES" -gt 1000000 ] || die "download is only $BYTES bytes, not the server archive"
say "archive is $BYTES bytes, sha256=$(sha256sum "$TARBALL" | cut -d' ' -f1)"

# --- extract ---------------------------------------------------------------
if [ ! -x "$EXTRACT/Server/omp-server" ] && [ ! -x "$EXTRACT/omp-server" ]; then
  say "extracting $TARBALL -> $EXTRACT"
  rm -rf "$EXTRACT"
  mkdir -p "$EXTRACT"
  tar -xzf "$TARBALL" -C "$EXTRACT" || die "extraction failed"
fi
# The published tarball has a top-level Server/ directory; tolerate both.
SRV=$EXTRACT/Server
[ -d "$SRV" ] || SRV=$EXTRACT
[ -x "$SRV/omp-server" ] || die "omp-server binary not found under $EXTRACT"
say "server binary: $SRV/omp-server ($(file -b "$SRV/omp-server" | cut -d, -f1-2))"

# Report any unresolved i386 shared library by name instead of letting the
# loader print "error while loading shared libraries" and exit 127.
MISSING=$(ldd "$SRV/omp-server" 2>/dev/null | awk '/not found/ {print $1}' | sort -u | tr '\n' ' ')
MISSING=${MISSING% }
if [ -n "${MISSING// /}" ]; then
  if [ "$SKIP_DEP_CHECK" = 1 ]; then
    echo "WARN: --skip-dep-check set, unresolved i386 libraries: $MISSING" >&2
  else
    PKGS=""
    for l in $MISSING; do
      case "$l" in
        libatomic.so.*)                                 PKGS="$PKGS libatomic1:i386" ;;
        libstdc++.so.*)                                 PKGS="$PKGS libstdc++6:i386" ;;
        libz.so.*)                                      PKGS="$PKGS zlib1g:i386" ;;
        libc.so.*|libm.so.*|libdl.so.*|libpthread.so.*) PKGS="$PKGS libc6:i386" ;;
        *)                                              PKGS="$PKGS $l" ;;
      esac
    done
    # dedupe while keeping order
    PKGS=$(printf '%s\n' $PKGS | awk '!seen[$0]++' | tr '\n' ' ')
    die "omp-server cannot start: missing i386 libraries: $MISSING
      Install them:
        sudo dpkg --add-architecture i386
        sudo apt-get update
        sudo apt-get install -y $PKGS"
  fi
fi

# --- install the library ---------------------------------------------------
LIB_NAME=$(basename "$LIB")
if [ "$MODE" = plugin ]; then
  DEST=plugins
  LEGACY_PLUGINS="[\"$LIB_NAME\"]"
  WANT='[DialogGuard] plugin loaded'
else
  DEST=components
  # components/ is scanned automatically; an entry in legacy_plugins would only
  # make open.mp look for plugins/<name> and log a "plugin not found" error.
  LEGACY_PLUGINS='[]'
  WANT='[DialogGuard] loaded'
fi
mkdir -p "$SRV/$DEST"
cp -f "$LIB" "$SRV/$DEST/$LIB_NAME"
say "installed $LIB -> $SRV/$DEST/$LIB_NAME"

# --- config ----------------------------------------------------------------
# Minimal but complete enough to boot and stay up: no announce (no masterlist
# traffic in CI), the shipped gungame mode as the main script so the pawn VM
# initialises, and our library wired in per mode.
cat >"$SRV/config.json" <<JSON
{
  "name": "DialogGuard smoke",
  "announce": false,
  "enable_query": false,
  "max_players": 8,
  "rcon": { "enable": false, "password": "" },
  "network": { "port": $PORT, "use_lan_mode": true },
  "logging": { "enable": true, "file": "log.txt" },
  "pawn": {
    "main_scripts": ["gungame 1"],
    "legacy_plugins": $LEGACY_PLUGINS
  }
}
JSON
say "wrote $SRV/config.json (mode=$MODE, port=$PORT, legacy_plugins=$LEGACY_PLUGINS)"

# --- run -------------------------------------------------------------------
say "starting omp-server for ${RUN_SECONDS}s (timeout -> 124 means it stayed up)"
set +e
( cd "$SRV" && exec timeout -s TERM -k 5 "$RUN_SECONDS" ./omp-server ) 2>&1 | tee "$LOG"
RC=${PIPESTATUS[0]}
set -e

echo
say "assertions (exit=$RC, log=$LOG, mode=$MODE, installed to $DEST/)"
check_run "$RC" "$LOG" "$WANT" || exit 1
