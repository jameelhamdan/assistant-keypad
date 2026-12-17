// The home-screen faces: one file per face in this folder, each drawing the body of the shown
// session's icon. ui.cpp adds what every face shares on top (orbiting subagents, the background
// ring, the attention / done / error badges), so a face only draws itself.
#pragma once

// U8g2lib.h must come first: Arduino_GFX enables its U8g2 font engine only when that header is available.
#include <U8g2lib.h>
#include <Arduino_GFX_Library.h>
#include <stdint.h>

#include "../model.h"

constexpr float TAU = 6.2831853f;

constexpr uint16_t rgb(uint8_t r, uint8_t g, uint8_t b) {
    return (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
}

// One frame of a face.
struct FaceFrame {
    Arduino_GFX *g;
    float cx, cy, r;            // center and size (r ~ the radius it may fill)
    float t;                    // seconds, for motion
    float e;                    // how busy the session is: 0 still .. 1 working hard
    Phase phase;
    uint16_t c;                 // the state color
    uint16_t bg, text, faint;   // theme colors
    bool tired;                 // stopped by the usage limit (an error titled "Usage limit")
    uint8_t sub;                // subagents running
};

struct FaceDef {
    const char *name;
    void (*draw)(const FaceFrame &f);
    bool ownMotion = false;   // shows working itself: no orbiting dots / subagent sparks on top
    bool steadyColor = false; // always in the state's color: "needs you" is not shown by blinking it grey
};

// ---- helpers ----
// Claude's 12-ray starburst. `pulse` (0..1) makes the rays breathe one after another.
void faceSpark(Arduino_GFX *g, float cx, float cy, float r, float rot, uint16_t c, float pulse = 0, float t = 0);

// A sprite color: the character in a sprite row and what it is drawn in ('.' and unlisted ones are skipped).
struct Ink {
    char ch;
    uint16_t c;
};

// Pixel art: a grid of u x u blocks from (x0, y0).
struct PixelGrid {
    Arduino_GFX *g;
    int16_t x0, y0, u;
    void px(int col, int row, uint16_t c) const { g->fillRect(x0 + col * u, y0 + row * u, u, u, c); }
    // Draws rows of equal length. `shift` (optional) moves a pixel sideways by what it returns, or skips it
    // when it returns SKIP: for parts that move (hair swaying) or are drawn in a later pass.
    static constexpr int SKIP = -32768;
    void sprite(const char *const *rows, int h, const Ink *inks, int nInks,
                int (*shift)(int row, char ch, const void *ctx) = nullptr, const void *ctx = nullptr) const;
};

// A small pixel picture (decorations: stars, hearts, notes...).
struct Sprite {
    const char *const *rows;
    uint8_t h;
};

// Decorations drifting up the free strips left and right of a face, each fading out at the top.
// `kinds` are drawn with `inks`; `count` at once, one rise every `period` seconds; rows wiggle sideways by up
// to `wiggle` pixels (a leek waving).
struct Drift {
    const Sprite *const *kinds;
    uint8_t nKinds, count;
    float period, wiggle;
};
void faceDrift(Arduino_GFX *g, const Drift &d, const Ink *inks, int nInks, float t, int16_t u, uint16_t fade,
               int16_t leftX0, int16_t leftX1, int16_t rightX0, int16_t rightX1, int16_t top, int16_t bottom);

// ---- the faces ----
extern const FaceDef FACE_SPARK, FACE_BLOB, FACE_CLAWD, FACE_VOCALOID;

uint8_t faceCount();
const FaceDef &faceAt(uint8_t i);   // out of range: the first
