# Karabas ESP Flash

[Русская версия](README.ru.md)

A core of the Karabas Go board family (Xilinx Spartan-6 XC6SLX25) that writes a fresh AT firmware into the ESP8266 Wi-Fi module of the board. It needs no PC, no USB-UART adapter and no buttons. The core talks to the ROM loader of the module and writes **ESP8266 NonOS AT 1.7.6 (SDK 3.0.6)**, the last release of that line. The firmware is built into the core.

Use it when a module runs an old AT firmware (1.2, 1.5, ...), when an update over the air fails, or when the firmware of a module is broken. The ROM loader is in the mask ROM of the ESP8266, so a module with a broken or half-written firmware can still be flashed again.

| Board | Module lines | Status |
|---|---|---|
| Karabas Go (all revisions) | GPIO0 and RESET of the module on the FPGA | built, not yet run on a board |
| Karabas Mini rev C, D, F, F3 | GPIO0 and RESET of the module on the FPGA | checked: both ways flashed a module (AT 1.7.4 -> 1.7.6) |
| Karabas Mini G (rev G, G2, G3) | GPIO0 is not on the FPGA | needs [one wire](#mini-g-the-gpio0-wire); without it the core tells you so |

The core file `src/espflash.kg` is one file for all three boards.

Contents: [Getting started](#getting-started) · [The screens](#the-screens) · [What is written](#what-is-written) · [Mini G: the GPIO0 wire](#mini-g-the-gpio0-wire) · [How the core works](#how-the-core-works) · [Building](#building) · [Tests](#tests) · [Licence and sources](#licence-and-sources)

## Getting started

1. Copy `src/espflash.kg` to the root of the SD card.
2. Choose **Karabas ESP Flash** in the core menu. The core resets the module twice: once to read the version of its firmware (`AT+GMR`), once into the ROM loader. It then shows what it found.
3. Choose the way with **Up / Down** and press **Enter**:
   - **ROM loader, 115200**: uses only the commands of the ROM loader. About 45 s.
   - **esptool stub, 921600**: loads the flasher stub of esptool into the RAM of the module, sends deflated data and checks the MD5 of every part. About 10 s.
4. Do not switch the board off while it writes. At the end the core restarts the module and asks the new firmware for its version: **DONE** means it answered AT 1.7.6.0.
5. Wi-Fi settings: flashing erases them. Set Wi-Fi again in Setup of the boot menu.

**Ctrl+Alt+Backspace** leaves the core. **Enter** on a result screen checks the module again.

## The screens

| Module found | Writing | Done |
|---|---|---|
| ![found](docs/bench-mini-found.png) | ![writing](docs/bench-mini-writing.png) | ![done](docs/bench-mini-stub-done.png) |

The frames come from a Karabas Mini with a 1 MB module.

If the ROM loader does not answer, the core says why:
- **no wire**: the module boots its own firmware even with GPIO0 held low. This is a Mini G without the wire.
- **no answer**: neither the loader nor the AT firmware answers. The module is missing, has no power, or RESET does not work.

A flash smaller than 1 MB is refused: no AT 1.7.x fits there, and the module must be replaced.

## What is written

The core reads the size of the module's flash (its JEDEC id) and picks the layout:

| Flash | Layout | Firmware | Addresses |
|---|---|---|---|
| 1 MB | map 2 (512 KB + 512 KB) | Nano AT 1.7.6: Espressif's smaller AT, with reduced SSL | boot 0x0, user1 0x1000, RF cal 0xFB000, init data 0xFC000, blank 0x7E000 and 0xFE000 |
| 2 MB and more | map 5 (1024 KB + 1024 KB) | AT 1.7.6 | boot 0x0, user1 0x1000, RF cal 0x1FB000, init data 0x1FC000, blank 0xFE000 and 0x1FE000 |

The header of `boot_v1.7.bin` is set as esptool sets it: the flash size of the layout, 40 MHz, mode DIO (DOUT for an ESP8285). After a restart the new firmware answers at 115200 as usual. Details: [docs/IMAGE.md](docs/IMAGE.md) (in Russian).

## Mini G: the GPIO0 wire

On the Mini G the RESET of the module belongs to the RP2040, which resets the module at every core load. GPIO0, the pin that selects the ROM loader at a reset, goes to no pin of the FPGA. One wire fixes that. It runs from GPIO0 of the module to a free line of FPGA pin P12 (`CONF_IO3`), with a resistor of 330 ohm (300-470) in it.

| Revision | GPIO0 end | FPGA end |
|---|---|---|
| G2, G3 | R52 pad 1 (or U17 pin 18) | test point **TP12**, marked IO3 |
| G | R52 pad 1 (or U17 pin 18) | **pin 7 of U20** (HOLD# of the configuration flash, SOIC-8): rev G has no TP12 |

All the points are on the bottom side. The pictures show the board turned over:

![Mini G rev G2 / G3](docs/hotfix/minig-hotfix-g2g3-en.png)

![Mini G rev G](docs/hotfix/minig-hotfix-g-en.png)

The wire does not change the other cores. All of them keep this line high, which is the normal boot of the module. Before the FPGA is configured, the pull-up of GPIO0 (R52) holds it. Only ESP Flash pulls the line low. With the wire in place, the module enters the loader at the reset the firmware makes when the core loads. To try again, use **Reset ESP** in the OSD (Ctrl+Alt+Del).

The pictures are drawn by `docs/hotfix/minig_hotfix.py` from the KiCad files of the board (git history of karabas-mini-pcb).

## How the core works

- **CPU.** A small RISC-V SoC (VexRiscv, the base of the board test core), text screen in block RAM. The program is in `src/sw`.
- **UART to the module.** `ef_esp` has a bit time set by the program: 115200, 74880 for the boot log of the ROM, 921600 for the stub. It also drives GPIO0 and RESET: open drain on FPGA K5 / K6 of the Go and Mini, push-pull on P12 of the Mini G.
- **Firmware.** It travels in the core file (`roms/esp.bin`, 1.4 MB) and is loaded into the SRAM of the board.
- **ROM protocol.** SLIP frames, SYNC, READ_REG / WRITE_REG; the flash id comes from the SPI registers. FLASH_BEGIN uses the erase size of esptool, which works around the erase bug of the ESP8266 ROM. FLASH_DATA blocks of 1 KB, written in address order. See [docs/PROTOCOL.md](docs/PROTOCOL.md) (in Russian).
- **Stub.** MEM_BEGIN / MEM_DATA / MEM_END, then CHANGE_BAUDRATE. FLASH_DEFL_* sends the zlib data packed at build time; the boot image goes as plain data, since its header is patched. SPI_FLASH_MD5 checks every part against the MD5 of the build (the patched boot image against an MD5 the core computes).
- **Restart.** RESET with GPIO0 high on the Go and Mini; FLASH_END / RUN_USER_CODE on the Mini G. After a failed write on the Mini G the module is left in the loader, so Enter can try again.

## Building

Needs Xilinx ISE 14.7, the xPack RISC-V GCC (`riscv-none-elf-`) and Python 3.

```
cd src
make            # all boards: the program, the bundle, synthesis, implementation, espflash.kg
make mini       # one board
make -C sw      # only the program (then make <board>-core repacks the .kg without ISE)
```

## Tests

Seconds each, on the PC:

```
sh src/sw/host/test.sh                # SLIP, the ROM commands, the bundle, both ways of flashing against a model of the module
sh src/sw/host/run.sh                 # the screens as PNG frames (src/sw/host/out)
sh src/sw/host/esptool_check.sh       # esptool reads chip, MAC and flash id from the model
sh src/sw/host/esptool_write_check.sh # esptool write_flash --no-stub into the model
sh src/sw/host/esptool_stub_check.sh  # esptool uploads its stub into the model, write_flash -z --verify
sh src/sim/esp/run_esp_sim.sh         # ef_esp (iverilog)
sh src/sim/img/run_img_sim.sh         # ef_img (iverilog)
```

The esptool checks pin the model to an independent client. The model then checks the program of the core.

## Licence and sources

- The core: GPL-3.0 (`LICENSE`).
- ESP8266 NonOS AT 1.7.6 / SDK 3.0.6: binaries as shipped in [espressif/ESP8266_NONOS_SDK](https://github.com/espressif/ESP8266_NONOS_SDK) tag v3.0.6, ESPRESSIF MIT licence (`src/fw/LICENSE.espressif`, use on the ESP8266 only).
- The flasher stub: [esptool](https://github.com/espressif/esptool) `flasher_stub`, GPL-2.0-or-later (`src/fw/LICENSE.esptool`).
- Details in [src/fw/README.md](src/fw/README.md).
