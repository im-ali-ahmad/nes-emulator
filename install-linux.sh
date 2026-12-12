#!/bin/sh
set -Eeuo pipefail
cd -- "$(dirname -- "$0")"
pwd

if [[ -d build ]]; then
  rm -rf build
fi

mkdir build

LIB_C_FILES="
  emulator.c
  core/apu.c
  core/cpu.c
  core/mmu.c
  core/ppu.c
  core/cartridge/cartridge.c
"

LIB_CPP_CILES="
  core/cartridge/mapper.cpp
"

EXE_FILES="
  main.c
"

__COMPILE_FILES() {
  i=0

  for file in $LIB_C_FILES; do
    echo "Compiling $file..."
    cc -std=c23 -O3 -march=native -c $file -o build/$i.o -fPIC
    i=$((i + 1))
  done

  for file in $LIB_CPP_CILES; do
    echo "Compiling $file..."
    c++ -std=c++23 -O3 -march=native -c $file -o build/$i.o -fPIC
    i=$((i + 1))
  done
}

INSTALL_EXE() {
  echo ""
  echo "==================================="
  echo "INSTALLING NES-EMULATOR EXECUTEABLE"
  echo "==================================="

  i=0

  for file in $EXE_FILES; do
    echo "Compiling $file..."

    ext="${file##*.}"
    compiler=""
    std=""

    case $ext in
      "c")
        compiler="cc"
        std="c23"
        ;;
      "cpp")
        compiler="c++"
        std="c++23"
        ;;
    esac

    if [[ $compiler == "" ]]; then
      echo "Incompatible files found. $file"
      exit 1
    fi

    $compiler -std=$std -O3 -march=native -c $file -o build/$i.o -fPIC
    i=$((i + 1))
  done

  if [[ ! -e /usr/local/lib/libnes.so ]]; then
    echo "Emulator library is not installed. Install it first."
    exit 1
  fi

  echo "Linking exe..."
  cc build/*.o -march=native -fPIC $(pkg-config --cflags --libs sdl2) -lnes -lm -o build/nes

  echo "Copying exe..."
  sudo mkdir -p /usr/local/bin
  sudo cp build/nes /usr/local/bin/nes -f

  echo ""
  echo "Compiling nestest..."
  sudo cc nestest.c core/cpu.c -march=native -o /usr/local/bin/nes-nestest

  echo ""
  echo "App installed successfully."
  echo ""
  echo "Use:"
  echo "> /usr/local/bin/nes <nes-file>"

  rm -rf build
  exit 0
}

INSTALL_LIBRARY() {
  echo ""
  echo "==================================="
  echo "  INSTALLING NES-EMULATOR LIBRARY  "
  echo "==================================="

  INCLUDE="/usr/local/include/nes"

  if [[ -d $INCLUDE ]]; then
    sudo rm -rf $INCLUDE
  fi

  echo "Copying include files..."
  sudo mkdir -p $INCLUDE/core/{cartridge/mappers,cpu}
  sudo cp -aL include/emulator.h $INCLUDE/
  sudo cp -aL include/core/*.h $INCLUDE/core/
  sudo cp -aL include/core/cartridge/*.h $INCLUDE/core/cartridge/
  sudo cp -aL include/core/cartridge/mappers/*.hpp $INCLUDE/core/cartridge/mappers/
  echo ""

  __COMPILE_FILES
  echo ""
  echo "Linking library..."
  c++ -shared -march=native -O3 -fPIC build/*.o -o build/libnes.so

  echo "Copying library..."
  sudo mkdir -p /usr/local/lib
  sudo cp build/libnes.so /usr/local/lib/libnes.so -f
  sudo ldconfig

  echo ""
  echo "Library installed successfully."
  echo "Inspect $INCLUDE/emulator.h"
  echo ""
  echo "Use: (C)"
  echo "> #include <nes/emulator.h>"

  rm -rf build
  exit 0
}

case "${1:-}" in
  "lib") INSTALL_LIBRARY ;;
  "exe") INSTALL_EXE ;;
esac

echo "$0 lib ::  To install library."
echo "$0 exe ::  To install SDL all."

exit 1
