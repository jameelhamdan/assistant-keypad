// Everything the screen shows. The app fills it from host messages and key
// presses; the UI only reads it.
#pragma once

#include <stdint.h>

#include "config.h"
#include "link.h"

enum class Tone : uint8_t { Accent, Ok, Warn, Danger, Dim, Info };

// What a session is doing, as the host words it (host/keypad/core/sessions.py PHASES).
enum class Phase : uint8_t { Idle, Thinking, Tool, Agent, Swarm, Background, Attention, Done, Error };

struct SessionInfo {
    char id[9];
    int8_t slot;          // its key, 0-7
    char project[40];
    char name[40];        // session title, as on its terminal tab
    Phase phase;
    char title[64];
    char detail[240];
    char mode[24];        // Claude Code permission mode: "" (unknown), default, acceptEdits, plan, auto, dontAsk, bypassPermissions
    uint8_t sub, bg;      // subagents and background jobs running
    uint32_t startedAt;   // millis() estimate from `since`
    uint32_t activeAt;    // millis() estimate of its latest activity, from `ago`
    char ask[9];          // a permission request the keypad may answer (7 yes, 5 no); "" = none
    uint32_t askAt;       // millis() when that request arrived (keys are ignored for a moment)
};

// One entry of the mirrored transcript, drawn like the terminal:
// 'u' > prompt   'c' ⏺ Claude's text   't' ⏺ Tool(args)   'r' ⎿ result
// Its text is NUL-terminated in StatusModel::logText. Claude's text may carry
// style markers: \x01 toggles bold (headings, **bold**), \x02 toggles code, \x03 toggles dim (italics, quotes).
struct LogEntry {
    char k;
    uint16_t off;
};

constexpr char MARK_BOLD = '\x01', MARK_CODE = '\x02', MARK_DIM = '\x03';
inline bool isMark(char c) { return c >= MARK_BOLD && c <= MARK_DIM; }

struct StatusModel {
    uint8_t n;
    SessionInfo s[MAX_SESSIONS];   // in the host's order (latest activity first)
    char sel[9];                   // the session shown
    uint8_t nLog;
    LogEntry log[MAX_LOG]; // transcript of the selected session, oldest first
    char *logText;         // LOG_POOL bytes (PSRAM)
    uint16_t logVer;       // bumped whenever the transcript changes (the renderer re-wraps)
};

// Home: the shown session. Its face is the full-screen icon, or (card) the icon with its details and a
// strip of every session on its key. Detail: the shown session's transcript. Holding the knob steps
// icon -> card -> transcript -> icon.
enum class Mode : uint8_t { Boot, Waiting, Home, Detail, Ota };

struct Model {
    Mode mode;
    uint8_t brightness;
    uint8_t face;             // index into the faces (faces/face.cpp)
    bool sound;
    bool full;                // always full brightness (never dims)
    bool dimmed;              // idle: backlight down; the next key only wakes it, something needing you wakes it fully
    uint32_t lastActivity;    // millis() of the last key, request or toast
    char name[25];
    char id[10];
    char host[32];            // host name from hello_ack
    bool paired;

    bool wifiHost;            // the host on Wi-Fi has said hello and is alive
    uint32_t lastHostAt;      // millis() of the last message from a host (0 = none since power-up)
    WifiState wifi;
    char ssid[33];
    char ip[16];
    int rssi;
    int8_t battery;           // percent, -1 unknown / on USB power
    bool usbPower;            // running from a wire: the screen never dims

    StatusModel status;
    int8_t view;              // index into status.s of the shown session (-1 = none)
    bool card;                // home shows the details card instead of the full-screen icon
    uint32_t switchedAt;      // millis() when the shown session last changed (the screen flashes it in)
    int16_t logScroll;        // transcript rows scrolled back from the newest (detail screen)
    int16_t logMax;           // set by the renderer

    char sent[64];            // "Switching to api" after a key, shown briefly
    uint32_t sentUntil;
    char toast[128];
    Tone toastTone;
    uint32_t toastUntil;

    int8_t otaPct;

    uint32_t demoAt, demoUntil;   // preview: the home face steps through every state (any key ends it)
};

extern Model model;
