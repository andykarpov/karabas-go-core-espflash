# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## Overview

"Karabas ESP Flash" (id `espflash`, `espflash.kg`): a core of the Karabas Go, Mini and Mini G (Xilinx Spartan-6 XC6SLX25 -2, ISE 14.7, XST) that flashes the on-board ESP8266 module with a built-in AT firmware (NonOS AT 1.7.6) through the ROM loader of the module, without a PC. Two ways, chosen by the user on screen: A = ROM loader protocol only at 115200; B = the esptool stub uploaded to the module RAM, 921600, deflated blocks, MD5 check.

Status: started 2026-12-12; Ф1-Ф4 merged; RELEASED 2026-12-12 (public, karabas-go cores.json Utilities, build 26121205). Open: Go and Mini G (wire) never on a board; docs/BACKLOG.md. Docs, in Russian: `docs/PLAN.md` (decisions, boards, phases), `docs/BACKLOG.md`. Follow the phases; record a changed decision in PLAN.md.

Boards (netlists checked 2026-12-12, see PLAN.md): Go (all revs) and Mini rev C-F3 have ESP GPIO0 on FPGA K5 and RST on K6: the core enters the loader itself. Mini G has neither on the FPGA: RST is RP2040 GPIO29 (the firmware pulses it at every core load, after configuration), GPIO0 needs the hotfix wire to TP12 (FPGA P12). The core must detect and say when the board / wire does not fit.

Base: the SoC of `../karabas-go-core-boardtest` (VexRiscv rv32im, `kg_l2_rpc`, tile text screen in BRAM, the menu look).

## Rules of the core

- Same style as the menu / boardtest. Every screen needs the user's approval (sketches / frames first).
- No exit item in the UI: Ctrl+Alt+Backspace (the Global Reset OSD item of `core.json`).
- Flashing a real module is destructive: on the bench only after the user's yes for that run.
- Base board set in Ф1 (all cores): audio peaks to the MCU, TAPE_IN / TAPE_OUT + `kg_tape_monitor`, MIDI_TX, ADC PCM1808, FT_CLK_OUT ~8 MHz on Mini / Mini G.
- Board rules of our cores: syncs always present, Go `FDC_*` outputs 0 when unused, Mini G2 SDRAM `~CS` on T3, OSD switch index = item position unless `"index"`, Verilog-2001 for XST, map / par with `-t 2` first, builds via `src/Makefile`.
- Sims and tests run in seconds; a long sim only after asking. At most 2-3 sims in parallel.
- `karabas-go-modules` is shared with other sessions: change it only in a git worktree, PR there, then move the submodule.
- Before a step that needs the board or the HDMI capture, tell the user and ask (each run); take an hwq ticket; capture frames only after a yes; ask before a firmware flash.
- Git: public repo `andykarpov/karabas-go-core-espflash` (a merge to master = a release through the karabas-go sync); one branch per phase of `docs/PLAN.md`, one PR into master at its end; never push master directly after the initial commit. Stage explicit paths.

## Memory

The Claude Code memory of this repo is shared with all karabas-go repos: `~/.claude/projects/<this project>/memory` is a symlink to `../karabas-go-notes` (private repo `andykarpov/karabas-go-notes`). Note of this core: `esp8266-rom-flash.md`; commit and push the notes after every memory change.
