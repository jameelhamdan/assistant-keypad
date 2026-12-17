#include "sound.h"

#include <Arduino.h>

#include "config.h"

namespace {

struct Note {
    uint16_t hz;   // 0 = rest
    uint16_t ms;
};

const Note ATTENTION[] = {{880, 90}, {0, 40}, {1175, 90}, {0, 40}, {880, 90}, {0, 0}};
const Note DONE[] = {{784, 80}, {1047, 80}, {1319, 140}, {0, 0}};
const Note ERROR_[] = {{392, 160}, {0, 40}, {262, 260}, {0, 0}};
const Note CLICK[] = {{2000, 12}, {0, 0}};
const Note HELLO[] = {{1047, 70}, {1568, 110}, {0, 0}};

const Note *cur = nullptr;
uint32_t noteEnd = 0;
bool muted = false, ok = false;

void out(uint16_t hz) {
    if (!ok) return;
    if (hz) ledcWriteTone(PIN_SPEAKER, hz), ledcWrite(PIN_SPEAKER, SPEAKER_DUTY);
    else ledcWrite(PIN_SPEAKER, 0);
}

void start(const Note *n) {
    cur = n;
    out(n->hz);
    noteEnd = millis() + n->ms;
}

}  // namespace

void soundBegin() {
    if (PIN_SPEAKER < 0) return;
    ok = ledcAttach(PIN_SPEAKER, 2000, 8);
    out(0);
}

void soundMute(bool m) {
    muted = m;
    if (m) cur = nullptr, out(0);
}

void soundPlay(Chime c) {
    if (muted || !ok) return;
    switch (c) {
        case Chime::Attention: start(ATTENTION); break;
        case Chime::Done: start(DONE); break;
        case Chime::Error: start(ERROR_); break;
        case Chime::Click: start(CLICK); break;
        case Chime::Hello: start(HELLO); break;
        default: break;
    }
}

void soundPoll() {
    if (!cur || (int32_t)(millis() - noteEnd) < 0) return;
    cur++;
    if (!cur->ms) {
        cur = nullptr;
        out(0);
        return;
    }
    start(cur);
}
