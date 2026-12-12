# Протокол загрузчика ESP8266 (Ф0, 2026-12-12)

Источник: esptool 4.7-dev (`/opt/esptool`, коммит 7c037e6, GPL-2.0-or-later): `esptool/loader.py`,
`esptool/targets/esp8266.py`, `esptool/cmds.py`, `flasher_stub/`. Ниже только то, что нужно ядру.

## Вход в загрузчик

GPIO0 = 0 (GPIO2 = 1, GPIO15 = 0: подтяжки модуля), импульс RST. ROM пишет на 74880 (кварц 26 МГц)
строку `ets Jan  8 2013,rst cause:2, boot mode:(1,7)`: **boot mode 1 = UART-загрузчик**, 3 = флешка.
Дальше ROM подстраивает скорость по `SYNC` (автобод), ядро работает на 115200.

## Кадр

SLIP: каждый пакет между `C0` ... `C0`; внутри `C0` -> `DB DC`, `DB` -> `DB DD`.

Запрос (little endian): `00`, op (1 байт), длина данных (2), checksum (4), данные.
Ответ: `01`, op, длина (2), val (4), данные. Последние 2 байта данных ответа ROM ESP8266 = статус:
первый != 0 = ошибка, второй = причина. Ответ с чужим op пропускать (ESP8266 шлёт лишние ответы на
SYNC), до 100 попыток.

checksum = XOR всех байт полезной нагрузки блока, начальное 0xEF (только для *_DATA, иначе 0).

## Команды

| op | Имя | Данные | ROM | stub |
|---|---|---|---|---|
| 08 | SYNC | `07 07 12 20` + 32 x `55` | да (val != 0) | да (val = 0) |
| 0A | READ_REG | addr | да | да |
| 09 | WRITE_REG | addr, value, mask, delay_us | да | да |
| 05 | MEM_BEGIN | size, blocks, blocksize (0x1800), offset | да | да |
| 07 | MEM_DATA | len, seq, 0, 0 + данные (checksum) | да | да |
| 06 | MEM_END | flag (1 = не запускать), entry | да | да |
| 02 | FLASH_BEGIN | erase_size, blocks, blocksize (0x400), offset | да (стирает сразу) | да |
| 03 | FLASH_DATA | len, seq, 0, 0 + данные (checksum) | да | да |
| 04 | FLASH_END | flag (0 = перезагрузка, 1 = остаться) | да (выходит из загрузчика) | да |
| 0F | CHANGE_BAUDRATE | new, old | нет | да |
| 10-12 | FLASH_DEFL_BEGIN / DATA / END | как FLASH_*, данные zlib | нет | да |
| 13 | SPI_FLASH_MD5 | addr, size, 0, 0 -> 16 байт MD5 | нет | да |
| D0 / D1 | ERASE_FLASH / ERASE_REGION | - / offset, size | нет | да |
| D2 | READ_FLASH | offset, len, packet, inflight | нет | да |
| D3 | RUN_USER_CODE | - | нет | да |

Тайм-ауты esptool: обычный 3 с; SYNC 0.1 с; MEM_END в ROM 0.2 с (ошибку не считать); стирание в ROM
30 с на МБ; MD5 8 с на МБ. Подключение: до 7 попыток (сброс), в каждой до 5 SYNC; после удачного
SYNC дочитать ещё 7 ответов (ESP8266 шлёт их пачкой). Блок записи: до 3 попыток.

## Модуль: чип, MAC, флешка

- Чип: READ_REG 0x40001000 (`CHIP_DETECT_MAGIC_REG_ADDR`) = 0xFFF0C101 у ESP8266.
- eFuse: 0x3FF00050 / 54 / 58 / 5C. ESP8285 (флешка внутри): бит 4 или бит 80. Для ESP8285 режим
  флешки **DOUT**, иначе можно DIO / QIO.
- MAC: OUI из MAC3 (0x3FF0005C), если он 0: `18:FE:34` (MAC1[23:16] = 0) или `AC:D0:74` (= 1);
  младшие байты MAC1[15:0], MAC0[31:24].
- JEDEC ID (`flash_id` без stub): SPI-регистры, база 0x60000200: USR 0x1C, USR1 0x20, USR2 0x24,
  W0 0x40, CMD 0x00. Порядок: прочитать USR / USR2; USR1 = (24 - 1) << 8 (MISO 24 бита); USR =
  `1<<31 | 1<<28`; USR2 = `7<<28 | 0x9F`; W0 = 0; CMD = `1<<18`; ждать, пока бит 18 CMD не сбросится;
  прочитать W0 (биты 7:0 = производитель, 15:8 = тип, 23:16 = log2 объёма: 0x14 = 1 МБ, 0x15 = 2 МБ, 0x16 = 4 МБ,
  0x13 = 512 КБ); вернуть USR / USR2. Перед этим `FLASH_BEGIN(0, 0)` (так esptool подключает
  флешку в ROM ESP8266).

## Запись: способ A (ROM)

- `FLASH_BEGIN`: блок 0x400 байт; **ошибка стирания ROM**: стирать с поправкой esptool
  `get_erase_size(offset, size)`:
  ```
  num = ceil(size / 4096); start = offset / 4096
  head = 16 - start % 16; if num < head: head = num
  erase = (num < 2*head) ? (num + 1) / 2 * 4096 : (num - head) * 4096
  ```
- `FLASH_DATA` по 0x400 (последний блок дополнить 0xFF), до 3 повторов на блок.
- `FLASH_END` в ROM выходит из загрузчика: слать только в самом конце (или не слать, а сбросить RST).
- Прочитать флешку ROM ESP8266 не умеет (READ_FLASH_SLOW нет): проверка = контрольная сумма каждого
  блока + обычная загрузка и `AT+GMR`.
- Время на 115200 (~11.5 КБ/с без кадров): ~0.5 МБ около 45 с плюс стирание.

## Запись: способ B (stub)

- stub ESP8266 из esptool: `stub_flasher_8266.json`: text 8248 байт @0x4010D000, data 768 байт
  @0x3FFFACA8, entry 0x4010D004. Загрузка: MEM_BEGIN / MEM_DATA (блоки 0x1800) для text и data,
  MEM_END(entry). stub отвечает SLIP-пакетом `OHAI`.
- Дальше `CHANGE_BAUDRATE(921600, 115200)`, пауза 50 мс, сброс входа.
- `FLASH_DEFL_BEGIN(size несжатый, blocks сжатых, 0x400, offset)` (stub стирает сам по ходу),
  `FLASH_DEFL_DATA` по 0x400 байт zlib-потока (сжимает сборка, уровень 9), `FLASH_DEFL_END(1)`.
- `SPI_FLASH_MD5(offset, size)` -> сравнить с MD5, посчитанным при сборке.
- Выход в прошивку: RST при GPIO0 = 1 (или `FLASH_BEGIN(0,0)` + `FLASH_END(0)`).
- Лицензия stub: GPL-2.0-or-later (`flasher_stub/`, miniz MIT внутри); в ядре кладём JSON как есть,
  с уведомлением и ссылкой на исходник.

## Заголовок образа (offset 0)

Байт 0 = 0xE9, байт 2 = режим (0 QIO, 1 QOUT, 2 DIO, 3 DOUT), байт 3 = размер << 4 | частота
(размер 0x2 = 1 МБ map 2, частота 0x0 = 40 МГц). esptool правит байты 2-3 только у образа по адресу 0.
Ядро пишет `boot_v1.7.bin` с режимом из таблицы выше (ESP8285 -> DOUT, иначе DIO: безопасно для
всех ESP-07 / ESP-12) и размером по раскладке (`docs/IMAGE.md`).
