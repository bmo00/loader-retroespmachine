#!/usr/bin/env bash
# Downloads the components the loader is built with, which are not kept in this repository, and
# applies patches/*.patch to them. Used by the workflows and to build by hand; a component already
# there is left as it is (delete its folder to get it again).
#   arduino     Arduino-ESP32 2.0.17 (FabGL needs its headers)
#   fabgl       FabGL 484eeac                               + patches/fabgl-*.patch
#   bluepad32   Bluepad32 4.2.0, the last one for ESP-IDF 4.4 + patches/bluepad32-*.patch
#   btstack     the BTstack that Bluepad32 4.2.0 brings, with its own patch, laid out as a component
#               the way its port/esp32/integrate_btstack.py does + patches/btstack-*.patch
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p components

apply() {  # apply <component> <start of the names of its patch files>
  for p in patches/"$2"-*.patch; do
    [ -e "$p" ] || continue
    git apply --directory="components/$1" "$p"
    echo "  $p"
  done
}

if [ ! -d components/arduino ]; then
  git clone -q --depth 1 -b 2.0.17 https://github.com/espressif/arduino-esp32 components/arduino
fi

if [ ! -d components/fabgl ]; then
  git clone -q https://github.com/fdivitto/FabGL components/fabgl
  git -C components/fabgl checkout -q 484eeac
  apply fabgl fabgl
fi

if [ ! -d components/bluepad32 ] || [ ! -d components/btstack ]; then
  rm -rf components/bluepad32 components/btstack
  tmp=$(mktemp -d)
  trap 'rm -rf "$tmp"' EXIT
  git -c advice.detachedHead=false clone -q --depth 1 -b 4.2.0 https://github.com/ricardoquesada/bluepad32 "$tmp/bp"
  git -C "$tmp/bp" submodule update -q --init --depth 1
  bs="$tmp/bp/external/btstack"
  git -C "$bs" apply "$tmp"/bp/external/patches/*.patch
  cp -r "$bs/port/esp32/components/btstack" components/btstack
  # the audio codecs are not built, but btstack.h includes their headers
  for d in src 3rd-party/md5 3rd-party/micro-ecc 3rd-party/yxml platform/freertos \
           3rd-party/bluedroid/decoder/include 3rd-party/bluedroid/encoder/include 3rd-party/lc3-google/include; do
    mkdir -p "components/btstack/$(dirname "$d")"
    cp -r "$bs/$d" "components/btstack/$d"
  done
  mkdir -p components/btstack/platform/embedded
  cp "$bs/platform/embedded/hal_time_ms.h" components/btstack/platform/embedded/
  cp -r "$tmp/bp/src/components/bluepad32" components/bluepad32
  apply btstack btstack
  apply bluepad32 bluepad32
fi
echo "components ready"
