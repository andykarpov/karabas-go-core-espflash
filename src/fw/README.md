# The firmware ESP Flash writes

- `at176/`: ESP8266 NonOS AT 1.7.6 (SDK 3.0.6), from the GitHub tag **v3.0.6** of
  [espressif/ESP8266_NONOS_SDK](https://github.com/espressif/ESP8266_NONOS_SDK) (commit 8e1386548cdc), `bin/`:
  `boot_v1.7.bin`, `blank.bin`, `esp_init_data_default_v08.bin`, `at/512+512/user1.1024.new.2.bin` (Nano AT, 1 MB
  flash), `at/1024+1024/user1.2048.new.5.bin` (AT, 2 MB and more). The files are as shipped; sha256 in
  `docs/IMAGE.md` (`sw/tools/test_mkbundle.py` checks them). Licence: `LICENSE.espressif` (ESPRESSIF MIT: use on the
  ESP8266 only, keep the notice).
- `stub_flasher_8266.json`: the flasher stub of [esptool](https://github.com/espressif/esptool) (commit 7c037e6,
  `esptool/targets/stub_flasher/`), as is. Licence: GPL-2.0-or-later, `LICENSE.esptool`; its source is
  `flasher_stub/` of esptool.

`sw/tools/mkbundle.py` packs them into `roms/esp.bin` (loaded at 0x400000 of espflash.kg into the SRAM).
