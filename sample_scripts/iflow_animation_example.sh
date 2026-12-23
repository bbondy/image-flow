#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BIN="$ROOT_DIR/build/bin/image_flow"
if [[ ! -x "$BIN" ]]; then make -C "$ROOT_DIR"; fi

{
  echo 'add-layer name=Paper fill=249,244,228,255'
  echo 'add-layer name=Dot'
  echo 'draw-fill-circle path=/1 cx=24 cy=60 radius=15 rgba=25,95,150,255'
  for i in {0..24}; do
    echo "set-transform path=/1 translate=$((i*9)),$((i*(i-24)/4))"
    echo "set-layer path=/1 opacity=0.$((36+i*2))"
    echo 'frame delay_cs=5'
  done
  echo 'frame delay_cs=60'
} | "$BIN" ops --width 264 --height 90 --stdin --animate "$ROOT_DIR/build/output/images/dot.gif" --loop-count 0
