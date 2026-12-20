// Keypad simulator: the real app.cpp, ui.cpp and text/ run on the PC against stand-ins for the hardware.
// It reads commands on stdin and answers on stdout, so a script or a test can drive it:
//   msg <json>        a message from the host (screen, status, settings, ...)
//   key <n> [ms]      press and release key n (0 = encoder click) after holding it for ms
//   down <n> / up <n> press / release key n
//   turn <steps>      turn the encoder (+ clockwise)
//   spin <n> <ms>     n detents, one at a time, <ms> apart (a short gap is a fast hand)
//   wait <ms>         let simulated time pass
//   backlight          prints "BACKLIGHT <percent>", the brightness the keypad would set
//   power usb|battery  the power source (a wire never dims the screen)
//   host on|off       the simulated host pings every 2 s (default on); off shows the keypad's "waiting" state
//   shot <file.ppm>   write the current frame (320x170, binary PPM)
// Everything the keypad would send to the host is printed as "TX <json>".
#include <Arduino.h>
#include <stdio.h>
#include <string.h>


#include "app.h"
#include "config.h"
#include "input.h"
#include "link.h"
#include "power.h"
#include "model.h"
#include "ui.h"

uint32_t sim_now = 1000;
uint16_t sim_frame[320 * 170];
EspClass ESP;
SerialClass Serial;

// ---- stand-ins for link / input / store / ota / crypto ----
static MessageHandler handler;
void linkBegin(MessageHandler h, const char *) { handler = h; }
void linkPoll() {}
bool linkSend(Src, const char *json, size_t len) { printf("TX %.*s\n", (int)len, json); fflush(stdout); return true; }
void linkConfigure(const Stored &) {}
bool linkNetAuthed() { return true; }
const char *linkHost() { return "h-sim"; }
void linkNamePeer(const char *) {}
WifiStatus linkWifi() { return {WifiState::Up, "192.168.1.40", -52}; }

void storeLoad(Stored &s) {
    memset(&s, 0, sizeof s);
    s.brightness = 80;
    s.sound = true;
    strcpy(s.name, "Sim keypad");
    uint8_t key[32] = {};
    storeSetHost(s, "h-sim", key);   // a paired keypad
}
void storeSave(const Stored &) {}

#include "sound.h"
void soundBegin() {}
void soundPlay(Chime c) { printf("SOUND %d\n", (int)c); fflush(stdout); }
void soundPoll() {}
void soundMute(bool) {}

bool otaBegin(size_t, const char *, const char **) { return false; }
bool otaWrite(size_t, const char *, const char **) { return false; }
bool otaFinish(const char **) { return false; }
bool otaRunning() { return false; }
int otaPercent() { return 0; }
void otaAbort() {}

static bool simUsb = false;   // "power usb|battery": which power source the simulated keypad runs from
int8_t batteryPercent() { return simUsb ? -1 : 80; }
bool usbPowered() { return simUsb; }

bool hexDecode(const char *, uint8_t *, size_t) { return false; }
bool cryptoSelfTest() { return true; }

static KeyEvent q[64];
static int qn = 0, qh = 0;
static int32_t steps = 0;
static bool down_[16];
static uint32_t pressedAt[16];
void inputBegin() {}
void inputPoll() {}
bool inputNext(KeyEvent &ev) {
    if (qh == qn) { qh = qn = 0; return false; }   // drained: start over
    ev = q[qh++];
    return true;
}
int32_t inputTakeSteps() { int32_t s = steps; steps = 0; return s; }

static void push(uint8_t key, KeyAction a) {
    bool others = false;
    for (int i = 0; i < 16; i++) if (i != key && down_[i]) others = true;
    if (a == KeyAction::Press) { down_[key] = true; pressedAt[key] = sim_now; } else down_[key] = false;
    if (qn < 64) q[qn++] = {key, a, sim_now, pressedAt[key], !others};
}


// ---- frame loop, like main.cpp ----
static uint32_t lastFrame = 0, lastPing = 0;
static bool hostOn = true;   // plays the host's part: a ping every 2 s ("host off" silences it)
static void step(uint32_t ms) {
    for (uint32_t t = 0; t < ms; t += 20) {
        sim_now += 20;
        if (hostOn && sim_now - lastPing >= 2000) {
            static char ping[] = "{\"t\":\"ping\"}";
            char buf[32];
            strcpy(buf, ping);
            handler(buf, strlen(buf), Src::Net);
            lastPing = sim_now;
        }
        bool changed = appLoop();
        if (changed || sim_now - lastFrame > (uiAnimating(model) ? 120u : 1000u)) { uiRender(model); lastFrame = sim_now; }
    }
}

int main() {
    uiBegin();
    appBegin();
    if (getenv("SIM_TRACE")) fprintf(stderr, "[sim] booted\n");
    step(1400);   // past the splash
    if (getenv("SIM_TRACE")) fprintf(stderr, "[sim] splash done\n");
    char line[20000];
    while (fgets(line, sizeof line, stdin)) {
        size_t n = strlen(line);
        while (n && (line[n - 1] == '\n' || line[n - 1] == '\r')) line[--n] = 0;
        if (!strncmp(line, "msg ", 4)) {
            static char buf[20000];
            strcpy(buf, line + 4);
            handler(buf, strlen(buf), Src::Net);
            step(300);
        } else if (!strncmp(line, "key ", 4)) {
            int k = 0, hold = 120;
            sscanf(line + 4, "%d %d", &k, &hold);
            push(k, KeyAction::Press); step(hold); push(k, KeyAction::Release); step(200);
        } else if (!strncmp(line, "down ", 5)) { push(atoi(line + 5), KeyAction::Press); step(60);
        } else if (!strncmp(line, "up ", 3)) { push(atoi(line + 3), KeyAction::Release); step(60);
        } else if (!strncmp(line, "spin ", 5)) {
            int n = 0, gap = 200;   // "spin <detents> <ms between them>": one detent at a time, like a hand (negative: counter-clockwise)
            sscanf(line + 5, "%d %d", &n, &gap);
            for (int i = 0, d = n < 0 ? -1 : 1; i < (n < 0 ? -n : n); i++) { steps += d; step(gap); }
        } else if (!strncmp(line, "turn ", 5)) { steps += atoi(line + 5); step(200);
        } else if (!strncmp(line, "wait ", 5)) { step(atoi(line + 5));
        } else if (!strncmp(line, "shot ", 5)) {
            step(100);
            FILE *f = fopen(line + 5, "wb");
            if (f) {
                fprintf(f, "P6\n320 170\n255\n");
                for (int i = 0; i < 320 * 170; i++) {
                    uint16_t c = sim_frame[i];
                    uint8_t px[3] = {(uint8_t)((c >> 8) & 0xF8), (uint8_t)((c >> 3) & 0xFC), (uint8_t)((c << 3) & 0xF8)};
                    fwrite(px, 1, 3, f);
                }
                fclose(f);
            }
            printf("SHOT %s\n", line + 5); fflush(stdout);
        } else if (!strcmp(line, "backlight")) {   // what main.cpp would set the backlight to
            printf("BACKLIGHT %d\n", model.full ? 100 : model.dimmed && model.brightness > DIM_PCT ? DIM_PCT : model.brightness); fflush(stdout);
        } else if (!strncmp(line, "power ", 6)) { simUsb = !strcmp(line + 6, "usb");
        } else if (!strncmp(line, "host ", 5)) { hostOn = !strcmp(line + 5, "on"); lastPing = sim_now;
        } else if (!strcmp(line, "quit")) break;
    }
    return 0;
}
