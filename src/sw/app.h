// The ESP Flash program: the keys, the board, the frame of every screen (main.c); the screens (ui.c, Ф1 task 7).
#pragma once
#include <stdint.h>

// USB HID usage codes of the keys the screens use
enum { K_ENTER = 0x28, K_ESC = 0x29, K_SPACE = 0x2c, K_RIGHT = 0x4f, K_LEFT = 0x50, K_DOWN = 0x51, K_UP = 0x52,
       K_Y = 0x1c, K_N = 0x11 };

extern char board_name[16], fw_build[9];
uint32_t now_ms(void);
int next_key(void);                 // the next key pressed (0: none); polls the keyboard
void draw_frame(const char *foot1, const char *foot2);   // header, title, board line, footer: the screen cleared

// ui.c
void ui_searching(void);            // the screen while detect_run works
void ui_show(void);                 // the screen of the last detection (det of detect.h)
void ui_detect(void);               // detect, then show
void ui_key(int k);
