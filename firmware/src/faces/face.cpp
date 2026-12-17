// Shared drawing helpers for the faces, and the list of faces.
#include "face.h"

#include <math.h>
#include <string.h>

// Claude's starburst: 12 tapered rays, long and short in turn. `pulse` (0..1) makes the rays breathe
// one after another, like the terminal spinner.
void faceSpark(Arduino_GFX *cv, float cx, float cy, float r, float rot, uint16_t c, float pulse, float t) {
    for (int i = 0; i < 12; i++) {
        float a = rot + i * TAU / 12;
        float len = r * (i & 1 ? 0.6f : 1.0f) * (1 + pulse * 0.18f * sinf(t * 5 - i * 0.9f));
        float hw = r * 0.12f;
        float ca = cosf(a), sa = sinf(a);
        cv->fillTriangle((int16_t)(cx - sa * hw), (int16_t)(cy + ca * hw), (int16_t)(cx + sa * hw),
                         (int16_t)(cy - ca * hw), (int16_t)(cx + ca * len), (int16_t)(cy + sa * len), c);
    }
    cv->fillCircle((int16_t)cx, (int16_t)cy, (int16_t)(r * 0.2f) + 1, c);
}

void PixelGrid::sprite(const char *const *rows, int h, const Ink *inks, int nInks,
                       int (*shift)(int row, char ch, const void *ctx), const void *ctx) const {
    for (int row = 0; row < h; row++)
        for (int col = 0; rows[row][col]; col++) {
            char ch = rows[row][col];
            int dx = shift ? shift(row, ch, ctx) : 0;
            if (dx == SKIP) continue;
            for (int i = 0; i < nInks; i++)
                if (inks[i].ch == ch) {
                    px(col + dx, row, inks[i].c);
                    break;
                }
        }
}

void faceDrift(Arduino_GFX *g, const Drift &d, const Ink *inks, int nInks, float t, int16_t u, uint16_t fade,
               int16_t leftX0, int16_t leftX1, int16_t rightX0, int16_t rightX1, int16_t top, int16_t bottom) {
    for (int i = 0; i < d.count; i++) {
        float life = t / d.period + i / (float)d.count;
        float q = life - floorf(life);                       // 0 at the bottom .. 1 at the top
        uint32_t n = (uint32_t)floorf(life) * 2654435761u + i * 40503u;   // a new place and kind every rise
        const Sprite &s = *d.kinds[(n >> 7) % d.nKinds];
        bool right = i & 1;
        int16_t x0 = right ? rightX0 : leftX0, x1 = right ? rightX1 : leftX1;
        int16_t x = x0 + (int16_t)((n >> 11) % (uint32_t)(x1 - x0 > 1 ? x1 - x0 : 1)) + (int16_t)(sinf(t * 1.7f + i) * 3 * u);
        int16_t y = bottom - (int16_t)(q * (bottom - top));
        Ink faded[16];
        const Ink *use = inks;
        if (q > 0.8f) {   // fading out
            for (int k = 0; k < nInks && k < 16; k++) faded[k] = {inks[k].ch, fade};
            use = faded;
        }
        for (int row = 0; row < s.h; row++) {
            int16_t dx = d.wiggle ? (int16_t)lroundf(sinf(t * 3 + i * 1.3f) * d.wiggle * row / s.h) : 0;
            PixelGrid pg{g, (int16_t)(x + dx * u), y, u};
            const char *r = s.rows[row];
            for (int col = 0; r[col]; col++)
                for (int k = 0; k < nInks; k++)
                    if (use[k].ch == r[col]) {
                        pg.px(col, row, use[k].c);
                        break;
                    }
        }
    }
}

// ---- the faces, in the order the host numbers them (host/keypad/config.py FACES) ----
// To add one: write faces/<name>.cpp defining FACE_<NAME>, declare it in face.h, list it here
// and append its name to FACES in host/keypad/config.py.
static const FaceDef *const ALL[] = {&FACE_SPARK, &FACE_BLOB, &FACE_CLAWD, &FACE_VOCALOID};

uint8_t faceCount() { return sizeof(ALL) / sizeof(ALL[0]); }
const FaceDef &faceAt(uint8_t i) { return *ALL[i < faceCount() ? i : 0]; }
