// Keypad firmware configuration: LILYGO T-Display S3 + 2x4 key matrix + rotary encoder.
// The pin map is the one confirmed on the real board.
#pragma once

#include <stddef.h>
#include <stdint.h>

#ifndef KEYPAD_FW_VERSION
#define KEYPAD_FW_VERSION "dev"   // release builds pass the tag (Makefile, CI)
#endif

constexpr int PROTOCOL_VERSION = 5;
constexpr uint16_t TCP_PORT = 7470;

#if !defined(NATIVE_TEST) && (!defined(ARDUINO_USB_CDC_ON_BOOT) || ARDUINO_USB_CDC_ON_BOOT == 0)
#error "USB CDC on boot must be enabled: GPIO43/44 are key-matrix columns, not UART0."
#endif

// ---- Keys --------------------------------------------------------------------
// Labelled like the keypad:   top row    1 2 3 4
//                             bottom row 5 6 7 8
constexpr int8_t ROW_PINS[] = {17, 16};          // outputs, driven LOW one at a time
constexpr int8_t COL_PINS[] = {43, 44, 18, 21};  // INPUT_PULLUP
constexpr uint8_t NUM_ROWS = 2, NUM_COLS = 4;
constexpr uint8_t KEY_MAP[NUM_ROWS][NUM_COLS] = {{1, 2, 3, 4}, {5, 6, 7, 8}};
constexpr uint8_t NUM_KEYS = 8;
constexpr uint8_t KEY_ENC = 0;                   // encoder push switch

// The layout: every key is a session's key.
//   [1] [2] [3] [4]          home screen: a key shows the session on that key; the same key again
//   [5] [6] [7] [8]            brings its terminal tab to the front
//                            knob turn: previous / next session (transcript: scroll)
//                            knob press: bring the shown session's tab to the front
//                            knob hold: full-screen icon -> details card -> transcript -> icon
//                            transcript screen: 5 back, 7 bring to front, 1 brightness, 8 finished alert
constexpr uint8_t KEY_UP = 9, KEY_DOWN = 10;     // what a knob turn is called inside the app: above the physical keys 1-8
constexpr uint8_t KEY_ESC = 5, KEY_ENTER = 7, KEY_BRIGHT = 1, KEY_ALERT = 8;

constexpr int ENC_SW_PIN = 1;
constexpr int ENC_DT_PIN = 2;
constexpr int ENC_CLK_PIN = 3;

// ---- Display (fixed by the board) -----------------------------------------------
constexpr int PIN_LCD_POWER = 15, PIN_LCD_BL = 38;
constexpr int PIN_LCD_RST = 5, PIN_LCD_CS = 6, PIN_LCD_DC = 7, PIN_LCD_WR = 8, PIN_LCD_RD = 9;
constexpr int PIN_LCD_D[8] = {39, 40, 41, 42, 45, 46, 47, 48};
constexpr int PIN_BATTERY = 4;                   // ADC, 1:2 divider
// ---- Speaker (optional) -----------------------------------------------------------------
// A passive piezo buzzer or a small 8-32 ohm speaker: GPIO10 -> (100 ohm resistor for a speaker) -> + , - -> GND.
// Set to -1 to build without one.
constexpr int PIN_SPEAKER = 10;
constexpr uint8_t SPEAKER_DUTY = 96;    // 0-255 of the PWM high time: the volume (128 is loudest)

constexpr int16_t SCREEN_W = 320, SCREEN_H = 170;

// ---- Timing (ms) ------------------------------------------------------------------
constexpr uint32_t DEBOUNCE_MS = 30;
constexpr uint32_t LONG_PRESS_MS = 600;    // a knob held this long opens the transcript
constexpr uint32_t ANIM_MS = 50;           // a frame every 50 ms while something moves on screen
constexpr uint32_t FLASH_MS = 700;         // a session coming to the front is flashed in this long
constexpr uint32_t KNOB_QUICK_MS = 110;    // detents closer than this scroll text 2 rows at a time...
constexpr uint32_t KNOB_FAST_MS = 45;      // ...and closer than this, 4
constexpr uint32_t HOST_TIMEOUT_MS = 6000;
constexpr uint32_t HANDSHAKE_MS = 5000;
constexpr uint32_t SENT_MS = 1500;
constexpr uint32_t ASK_GUARD_MS = 700;    // a permission request takes no yes / no this soon after it appears
constexpr uint32_t DIM_AFTER_MS = 60000;   // no key and nothing needing you for this long: dim the screen
constexpr uint8_t DIM_PCT = 8;              // dimmed backlight (or the set brightness, if lower)

// ---- Limits -----------------------------------------------------------------------
constexpr size_t MSG_MAX = 16384;         // one JSON message from the host (whole Claude messages)
constexpr uint8_t MAX_SESSIONS = 8;
constexpr uint8_t MAX_LOG = 32;           // mirrored transcript entries of the selected session (scrollable)
constexpr size_t LOG_POOL = 12288;        // their text, in PSRAM
