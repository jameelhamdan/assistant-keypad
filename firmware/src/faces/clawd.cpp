// Face: a little pixel critter: a block body, two eyes, side arms and four legs. Its eyes and mouth follow
// the state (>< hard at work, ^^ happy, :3 content, xx failed...), it blinks, hops, dances and slumps, and a
// change of state is a little jump.
#include "face.h"

#include <math.h>

namespace {

// Eyes: 4 x 6 half-pixels, mouths: 6 x 3 ('#' a hole in the body, 'w' a glint, 'p' blush-pink).
using Pic = const char *const[];

Pic EYE = {"....", ".##.", ".##.", ".##.", ".##.", "...."};
Pic EYE_BLINK = {"....", "....", "....", "####", "....", "...."};
Pic EYE_UP = {".##.", ".##.", ".##.", "....", "....", "...."};
Pic EYE_SQUINT_L = {"##..", ".##.", "..##", ".##.", "##..", "...."};   // >
Pic EYE_SQUINT_R = {"..##", ".##.", "##..", ".##.", "..##", "...."};   // <
Pic EYE_HAPPY = {"....", ".##.", "#..#", "#..#", "....", "...."};       // ^
Pic EYE_CONTENT = {"....", "....", "#..#", ".##.", "....", "...."};     // u, eyes shut and smiling
Pic EYE_WIDE = {".##.", "####", "#w##", "####", ".##.", "...."};
Pic EYE_X = {"....", "#..#", ".##.", ".##.", "#..#", "...."};
Pic EYE_TIRED = {"....", "....", "####", ".##.", "....", "...."};

Pic MOUTH_CAT = {"#.##.#", ".#..#.", "......"};    // :3
Pic MOUTH_GRIT = {"......", "######", "......"};   // pressed tight: >_<
Pic MOUTH_SMILE = {"#....#", ".####.", "......"};
Pic MOUTH_GRIN = {"######", ".####.", "..pp.."};
Pic MOUTH_O = {"..##..", ".#..#.", "..##.."};
Pic MOUTH_FROWN = {"..##..", ".#..#.", "#....#"};
Pic MOUTH_FLAT = {"......", ".####.", "......"};
Pic MOUTH_HUM = {"......", "..##..", "......"};

uint16_t mix(uint16_t a, uint16_t b, int k) {   // a toward b, k/4 of the way
    int r = ((a >> 11) * (4 - k) + (b >> 11) * k) / 4, g = (((a >> 5) & 63) * (4 - k) + ((b >> 5) & 63) * k) / 4,
        bl = ((a & 31) * (4 - k) + (b & 31) * k) / 4;
    return (uint16_t)(r << 11 | g << 5 | bl);
}

float arc(float p) { return p < 0 || p > 1 ? 0 : 4 * p * (1 - p); }

struct Grid {
    Arduino_GFX *g;
    int16_t x0, y0, h;   // origin, half-pixel size
    uint16_t hole, glint, pink;
    void pic(const char *const *rows, int nRows, int col, int row, bool flip = false) const {
        for (int j = 0; j < nRows; j++)
            for (int i = 0; rows[j][i]; i++) {
                int len = 0;
                while (rows[j][len]) len++;
                char ch = rows[j][flip ? len - 1 - i : i];
                uint16_t c = ch == '#' ? hole : ch == 'w' ? glint : ch == 'p' ? pink : 0;
                if (ch == '#' || ch == 'w' || ch == 'p') g->fillRect(x0 + (col + i) * h, y0 + (row + j) * h, h, h, c);
            }
    }
};

void draw(const FaceFrame &f) {
    Arduino_GFX *cv = f.g;
    float cx = f.cx, cy = f.cy, t = f.t;
    Phase ph = f.phase;
    uint16_t c = f.c;
    int16_t u = (int16_t)(f.r * 1.1f / 7);   // one "pixel"
    if (u < 2) u = 2;
    int16_t hp = u / 2;                        // half a pixel: the face's grid

    // a new state: a little jump
    static int state = -1;
    static float since = -10;
    int nowState = (int)ph * 2 + f.tired;
    if (nowState != state) {
        if (state >= 0) since = t;
        state = nowState;
    }
    float tr = t - since;
    if (tr < 0) since = -10, tr = 10;   // the clock went back

    float rise = 0, xo = 0;   // pixels
    int squash = 0;           // half-pixels taken off the body's height (- stretches)
    int armL = 0, armR = 0;   // 0 at the sides, 1 up, -1 hanging
    float legE = 0;           // how fast the legs walk
    int lookX = 0, lookY = 0; // the eyes, in half-pixels
    const char *const *eyeL = EYE, *const *eyeR = EYE, *const *mouth = nullptr;
    bool blush = false, blinks = true;
    float sweat = -1;         // 0..1: a drop sliding down the side

    switch (ph) {
        case Phase::Idle: {
            squash = sinf(t * 1.6f) > 0.3f ? 1 : 0;   // breathing
            float u2 = fmodf(t, 9.0f);
            if (u2 > 2.5f && u2 < 4) lookX = -1;       // looking around now and then
            else if (u2 > 4.4f && u2 < 5.6f) lookX = 1;
            if (u2 > 6.5f && u2 < 8) mouth = MOUTH_CAT, armR = fmodf(u2, 0.5f) < 0.25f;   // :3 and a little wave
            break;
        }
        case Phase::Thinking:
            xo = sinf(t * 1.3f) * u * 0.6f;
            eyeL = eyeR = EYE_UP;
            lookX = sinf(t * 1.3f) > 0 ? 1 : 0;
            mouth = MOUTH_HUM;
            armR = 1;   // hand up, thinking
            break;
        case Phase::Tool: {   // working hard: >< and teeth clenched, hopping, legs going, sweating
            float p = fmodf(t, 0.5f) / 0.5f;
            rise = arc(p) * u * 1.6f;
            squash = p < 0.12f ? 2 : p > 0.9f ? 1 : -1;
            eyeL = EYE_SQUINT_L, eyeR = EYE_SQUINT_R, blinks = false;
            mouth = MOUTH_GRIT;
            legE = 1;
            bool up = sinf(t * 12) > 0;
            armL = up, armR = !up;
            sweat = fmodf(t, 1.6f) / 1.6f;
            break;
        }
        case Phase::Agent:
        case Phase::Swarm: {   // dancing: ^^, arms up in turn, faster with a crowd
            float sp = ph == Phase::Swarm ? 4.5f : 3.2f, s = sinf(t * sp);
            xo = s * u;
            rise = fabsf(s) * u * (ph == Phase::Swarm ? 1.4f : 0.9f);
            squash = fabsf(s) < 0.25f ? 1 : 0;
            eyeL = eyeR = EYE_HAPPY, blinks = false;
            mouth = MOUTH_SMILE;
            blush = true;
            armL = s > 0.3f, armR = s < -0.3f;
            legE = 0.6f;
            break;
        }
        case Phase::Background:   // content, humming :3, swaying, a foot tapping
            xo = sinf(t * 0.9f) * u * 0.5f;
            squash = sinf(t * 1.8f) > 0.6f ? 1 : 0;
            eyeL = eyeR = EYE_CONTENT, blinks = false;
            mouth = MOUTH_CAT;
            blush = true;
            break;
        case Phase::Attention: {   // a start, eyes wide, then a hop with its arms up
            float p = fmodf(t, 1.3f);
            eyeL = eyeR = EYE_WIDE;
            mouth = MOUTH_O;
            armL = armR = 1;
            if (p < 0.45f) xo = ((int)(t * 26) & 1) ? hp : -hp;   // trembling
            else rise = arc((p - 0.45f) / 0.5f) * u * 2.2f, squash = p < 0.5f ? 2 : -1;
            break;
        }
        case Phase::Done: {   // jumping for joy: ^^, a big grin, arms up in the air
            float p = fmodf(t, 1.2f) / 0.75f;
            rise = arc(p) * u * 3;
            squash = p > 1 && p < 1.2f ? 2 : p < 1 ? -1 : 0;
            eyeL = eyeR = EYE_HAPPY, blinks = false;
            mouth = p < 1 ? MOUTH_GRIN : MOUTH_SMILE;
            blush = true;
            armL = armR = p < 1 ? 1 : 0;
            break;
        }
        case Phase::Error:
            armL = armR = -1;
            if (f.tired) {   // out of usage: heavy lids, slow breaths
                eyeL = eyeR = EYE_TIRED, blinks = false;
                mouth = MOUTH_FLAT;
                squash = sinf(t * 1.1f) > 0 ? 3 : 2;
            } else {         // failed: x x, a frown, slumped, a shiver now and then
                eyeL = eyeR = EYE_X, blinks = false;
                mouth = MOUTH_FROWN;
                squash = 2;
                if (fmodf(t, 3.4f) < 0.3f) xo = ((int)(t * 24) & 1) ? hp : -hp;
            }
            break;
    }
    if (tr < 0.5f) {   // the jump of a new state
        float p = tr / 0.5f;
        rise += arc(p) * u * 2.5f;
        squash = p < 0.15f ? 2 : p > 0.85f ? 2 : -1;
        armL = armR = 1;
    }
    if (blinks) {
        float bt = fmodf(t + 0.5f, 3.7f);
        if (bt < 0.14f || (fmodf(t, 11.1f) > 10.8f && bt > 0.26f && bt < 0.4f)) eyeL = eyeR = EYE_BLINK, lookY = 0;
    }

    // the body: 12 x 8 pixels on four legs; squash takes rows off the top and widens it
    int16_t w = 12 * u + (squash > 0 ? squash * hp : 0), h = 8 * u - squash * hp;
    int16_t ground = (int16_t)(cy + 6 * u);
    int16_t legH = 2 * u;
    float top = cy - f.r * 1.1f + u;   // its raised hands stay clear of what is above the icon
    rise = fminf(rise, ground - legH - h - top);
    int16_t x0 = (int16_t)(cx - w / 2 + xo), y0 = (int16_t)(ground - legH - h - rise);
    cv->fillRect(x0, y0, w, h, c);
    // arms
    int arms[2] = {armL, armR};
    for (int side = 0; side < 2; side++) {
        int16_t ax = side ? x0 + w : x0 - 2 * u;
        if (arms[side] == 1) cv->fillRect(ax, y0 - u, 2 * u, 2 * u, c);   // a hand up at the top corner
        else if (arms[side] == -1) cv->fillRect(side ? ax : ax + u, y0 + 4 * u, u, 2 * u, c);
        else cv->fillRect(ax, y0 + 3 * u, 2 * u, 2 * u, c);
    }
    // legs: walking while it works, tucked in the air
    for (int i = 0; i < 4; i++) {
        int16_t lx = x0 + (w - 12 * u) / 2 + u + i * 3 * u;
        int16_t lh = legH;
        if (legE > 0) lh += (int16_t)(sinf(t * (10 + legE * 8) + i * 1.6f) * u * legE);
        if (rise > u) lh = u;
        if (ph == Phase::Background && i == 3) lh = fmodf(t, 0.8f) < 0.3f ? legH - hp : legH;   // tapping
        cv->fillRect(lx, y0 + h, u, lh > hp ? lh : hp, c);
    }
    // the face: eyes at pixel columns 2.5 and 7.5 (each 2 wide, 3 tall), the mouth under them
    Grid gr{cv, (int16_t)(x0 + (w - 12 * u) / 2), y0, hp, f.bg, f.text, mix(c, rgb(255, 120, 170), 2)};
    int eyeRow = 3 - squash / 2 + lookY;
    if (eyeRow < 1) eyeRow = 1;
    gr.pic(eyeL, 6, 5 + lookX, eyeRow);
    gr.pic(eyeR, 6, 15 + lookX, eyeRow, eyeR == EYE_HAPPY || eyeR == EYE_CONTENT || eyeR == EYE_WIDE);
    if (blush) {
        uint16_t b = mix(c, rgb(255, 120, 170), 2);
        cv->fillRect(gr.x0 + 2 * hp, y0 + (eyeRow + 6) * hp, 2 * hp, hp, b);
        cv->fillRect(gr.x0 + 20 * hp, y0 + (eyeRow + 6) * hp, 2 * hp, hp, b);
    }
    if (mouth) gr.pic(mouth, 3, 9 + lookX, eyeRow + 6 + (h > 6 * u ? 1 : 0));
    if (sweat >= 0 && sweat < 0.7f) {   // a drop sliding down beside the eye
        int16_t sx = x0 + w - u, sy = (int16_t)(y0 - u + sweat * 3 * u);
        cv->fillRect(sx, sy, hp, hp, f.text);
        cv->fillRect(sx - hp / 2, sy + hp, hp + hp / 2, hp, f.text);
    }
    if (ph == Phase::Thinking)   // thought dots over its head
        for (int i = 0; i < 3; i++)
            if (fmodf(t, 1.8f) > 0.3f * (i + 1))
                cv->fillRect((int16_t)(x0 + w + i * u), (int16_t)(y0 - 2 * u - i * u), hp + i * hp / 2, hp + i * hp / 2, c);
}

}  // namespace

const FaceDef FACE_CLAWD = {"Clawd", draw, false, true};
