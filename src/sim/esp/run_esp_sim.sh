#!/bin/sh
# tb_esp (iverilog): ef_esp in a uart loop. Seconds.
set -e
cd "$(dirname "$0")"
mkdir -p ../build
iverilog -g2005 -Wall -o ../build/tb_esp tb_esp.v ../../rtl/io/ef_esp.v ../../../modules/rtl/mem/kg_fifo.v 2>&1 | grep -v "timescale" || true
vvp -n ../build/tb_esp | grep -v "^VCD"
