#!/bin/sh
set -eu

root=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd -P)
case $(uname -m) in
  x86_64) arch=x64 ;;
  aarch64|arm64) arch=arm64 ;;
  *) printf '%s\n' 'Unsupported CPU architecture.' >&2; exit 1 ;;
esac

if [ ! -r "$root/main.pak64" ]; then
  printf '%s\n' 'Place the matching main.pak64 next to play.sh.' >&2
  exit 1
fi
libdir="$root/lib/$arch"
export PVZ_BASS_LIBRARY="$libdir/libbass.so"
export LD_LIBRARY_PATH="$libdir${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
export PVZ_APPDATA_DIR="${PVZ_APPDATA_DIR:-$root/data}"

# Folder downloads can lose their Unix executable bits.
prepare_engine() {
  engine="$root/bin/$arch/$1"
  [ -f "$engine/pvz_perf" ] || return 1
  if [ ! -x "$engine/pvz_perf" ]; then
    chmod u+x "$engine/pvz_perf" || return 1
  fi
}

backend=
case ${1-} in
  --vulkan10) backend=vulkan10; shift ;;
  --vulkan13) backend=vulkan13; shift ;;
esac
if [ -z "$backend" ]; then
  for candidate in vulkan13 vulkan10; do
    if prepare_engine "$candidate" && (cd "$engine" && timeout -k 2 15 ./pvz_perf --probe-renderer) 2>/dev/null; then
      backend=$candidate
      break
    fi
  done
fi
if [ -z "$backend" ]; then
  printf 'No compatible renderer could start on %s.\n' "$arch" >&2
  exit 1
fi

if ! prepare_engine "$backend"; then
  printf 'Renderer %s is unavailable on %s.\n' "$backend" "$arch" >&2
  exit 1
fi
converter="$engine/data/pvz_dat64_converter"
if [ -f "$converter" ] && [ ! -x "$converter" ]; then
  chmod u+x "$converter"
fi
ln -sfn "$root/main.pak64" "$engine/main.pak64"
printf 'Starting renderer %s.\n' "$backend"
cd "$engine"
exec ./pvz_perf "$@"
