#!/bin/sh
# tb_img (iverilog): ef_img with an SRAM model. Seconds.
set -e
cd "$(dirname "$0")"
mkdir -p ../build
iverilog -g2005 -Wall -o ../build/tb_img tb_img.v ../../rtl/mem/ef_img.v 2>&1 | grep -v "timescale" || true
vvp -n ../build/tb_img
