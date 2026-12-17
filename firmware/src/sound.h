// A passive piezo buzzer / small speaker on PIN_SPEAKER: short non-blocking chimes.
#pragma once

#include <stdint.h>

enum class Chime : uint8_t { None, Attention, Done, Error, Click, Hello };

void soundBegin();
void soundPlay(Chime c);   // replaces whatever is playing; ignored while muted
void soundPoll();          // call every loop: steps the notes
void soundMute(bool muted);
