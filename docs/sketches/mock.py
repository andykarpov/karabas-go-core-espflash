#!/usr/bin/env python3
"""Sketches of the ESP Flash screens (Ф0), drawn with the atlas / renderer of the board test core
(../karabas-go-core-boardtest/src/sw/tools: the same 80 x 30 tile screen, the same look).

  mock.py OUT_DIR"""
import os
import sys

BT = os.path.join(os.path.dirname(os.path.abspath(__file__)),
                  "../../../karabas-go-core-boardtest/src/sw/tools")
sys.path.insert(0, BT)
from atlas import Atlas          # noqa: E402
from mockup import Screen        # noqa: E402

TITLE = "Karabas ESP Flash"
BOARD = "Mini rev C-F  fw 26121001"


def frame(a, foot1, foot2):
    s = Screen(a)
    s.logo(0, 0)
    s.text(1, 5, TITLE, "text_a")
    s.text(s.cols - 1 - len(BOARD), 5, BOARD, "dim")
    s.uline(1, 6, s.cols - 2)
    s.text(1, s.rows - 2, foot1, "foot")
    s.text(1, s.rows - 1, foot2, "foot")
    return s


def kv(s, r, k, v, fg="text"):
    s.text(2, r, k, "dim")
    s.text(18, r, v, fg)


MODULE = [("Module", "ESP8266EX"), ("MAC", "5C:CF:7F:12:34:56"),
          ("Flash", "4 MB  Winbond EF 40 16"), ("Firmware", "AT 1.2.0.0  SDK 1.5.4"),
          ("New firmware", "AT 1.7.6.0  SDK 3.0.6  (2 MB layout, DIO)")]


def module_screen(a):
    s = frame(a, "Flashing erases the old firmware and its Wi-Fi settings",
              "Up/Down: choose  Enter: flash  Ctrl+Alt+Backspace: exit")
    s.text(2, 8, "Module", "text_a")
    s.pill(10, 8, "FOUND", "pass")
    s.text(19, 8, "ROM loader answers (GPIO0 / RESET lines ok)", "dim")
    for i, (k, v) in enumerate(MODULE):
        kv(s, 10 + i, k, v)
    s.button(2, 17, 40, "Flash: ROM loader, 115200", "active", "text_a", "left")
    s.text(44, 17, "about 1 min, our code only", "dim")
    s.button(2, 19, 40, "Flash: esptool stub, 921600", "button", "text_a", "left")
    s.text(44, 19, "about 15 s, MD5 check", "dim")
    return s


def confirm_screen(a):
    s = module_screen(a)
    for r in range(21, 27):
        s.fill(2, r, 76, "panel")
    s.text(4, 22, "Flash AT 1.7.6.0 with the ROM loader?", "text_a", "panel")
    s.text(4, 23, "Do not switch the board off until it says DONE.", "text", "panel")
    s.button(4, 25, 12, "Yes", "active", "text_a")
    s.button(18, 25, 12, "No", "button", "text_a")
    return s


STEPS = [("Erase", "pass", "4 areas  10.9 s"), ("Write", "run", ""), ("Verify", "idle", ""),
         ("Start", "idle", "")]
SHOW = {"pass": "PASS", "fail": "FAIL", "run": "RUN", "idle": " -- "}


def progress_screen(a, method="ROM loader, 115200", steps=STEPS, frac=0.63, foot=None):
    s = frame(a, foot or "Do not switch the board off", "Esc: stop (the module stays in the loader)")
    s.text(2, 8, "Flashing: " + method, "text_a")
    for i, (k, st, info) in enumerate(steps):
        r = 10 + 2 * i
        s.text(2, r, k, "dim")
        s.pill(12, r, SHOW[st], st)
        s.text(20, r, info)
        if st == "run":
            s.meter(20, r, 40, frac)
            s.text(62, r, f"{round(frac * 100)}%  265 / 421 KB")
    return s


def done_screen(a):
    steps = [("Erase", "pass", "4 areas  10.9 s"), ("Write", "pass", "448 KB  41.0 s"),
             ("Verify", "pass", "block checksums"), ("Start", "pass", "AT 1.7.6.0 answers")]
    s = progress_screen(a, steps=steps, foot="Set the Wi-Fi network again: boot menu Setup > Wi-Fi")
    s.text(1, s.rows - 1, "Ctrl+Alt+Backspace: exit" + " " * 60, "foot")
    s.text(2, 20, "DONE", "text_a")
    s.pill(8, 20, "PASS", "pass")
    s.text(15, 20, "the module runs AT 1.7.6.0  SDK 3.0.6", "text")
    return s


def fail_screen(a):
    steps = [("Erase", "pass", "4 areas  10.9 s"), ("Write", "fail", "block 112: no answer (3 tries)"),
             ("Verify", "idle", ""), ("Start", "idle", "")]
    s = progress_screen(a, steps=steps, foot="The module is in the loader: try again, or the other way")
    s.text(1, s.rows - 1, "Enter: choose  Ctrl+Alt+Backspace: exit" + " " * 40, "foot")
    s.button(2, 20, 40, "Try again: ROM loader, 115200", "button", "text_a", "left")
    s.button(2, 22, 40, "Flash: esptool stub, 921600", "active", "text_a", "left")
    return s


def nowire_screen(a):
    global BOARD
    old, BOARD = BOARD, "Mini G  fw 26121001"
    s = frame(a, "The other cores keep TP12 high: the module boots as before",
              "Enter: check again  Ctrl+Alt+Backspace: exit")
    BOARD = old
    s.text(2, 8, "Module", "text_a")
    s.pill(10, 8, "FAIL", "fail")
    s.text(17, 8, "no ROM loader: the module boots its firmware", "text")
    kv(s, 10, "Boot log", "boot mode:(3,6)  = from flash, GPIO0 high")
    kv(s, 11, "Firmware", "AT 1.7.6.0  SDK 3.0.6")
    s.text(2, 14, "Mini G has no GPIO0 line to the FPGA. Hotfix: one wire", "text")
    s.text(2, 15, "from GPIO0 of the module (U17 pin 18, or R52 pad 1)", "text")
    s.text(2, 16, "to test point TP12. See the README of the core.", "text")
    return s


if __name__ == "__main__":
    out = sys.argv[1]
    os.makedirs(out, exist_ok=True)
    a = Atlas()
    for name, fn in [("1_module", module_screen), ("2_confirm", confirm_screen),
                     ("3_progress", progress_screen), ("4_done", done_screen),
                     ("5_fail", fail_screen), ("6_minig_nowire", nowire_screen)]:
        fn(a).render().save(os.path.join(out, f"f0_{name}.png"))
    print("ok")
