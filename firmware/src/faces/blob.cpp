// Face: a soft blob that wobbles and turns.
#include "face.h"

#include <math.h>

namespace {

// A soft blob that wobbles and turns: its rim is a sum of slow waves.
void draw(const FaceFrame &f) {
    Arduino_GFX *cv = f.g;
    float cx = f.cx, cy = f.cy, r = f.r * 0.85f, t = f.t, e = f.e;
    uint16_t c = f.c;
    constexpr int N = 40;
    float rot = t * (0.3f + e * 1.6f), amp = 0.06f + e * 0.1f;
    auto rim = [&](int i, float &x, float &y) {
        float a = i * TAU / N;
        float k = 1 + amp * sinf(3 * a + rot * 2) + amp * 0.7f * sinf(5 * a - rot * 3 + 1) + 0.03f * sinf(t * 2);
        x = cx + cosf(a + rot) * r * k;
        y = cy + sinf(a + rot) * r * k;
    };
    float px, py, x, y;
    rim(0, px, py);
    for (int i = 1; i <= N; i++) {
        rim(i, x, y);
        cv->fillTriangle((int16_t)cx, (int16_t)cy, (int16_t)px, (int16_t)py, (int16_t)x, (int16_t)y, c);
        px = x, py = y;
    }
    // a highlight and two eyes that blink
    cv->fillCircle((int16_t)(cx - r * 0.35f), (int16_t)(cy - r * 0.4f), (int16_t)(r * 0.12f), f.text);
    bool blink = fmodf(t, 3.7f) < 0.12f;
    float ex = r * 0.28f, ey = cy - r * 0.02f + sinf(t * 2) * 2;
    for (int s = -1; s <= 1; s += 2) {
        if (blink) cv->fillRect((int16_t)(cx + s * ex - r * 0.1f), (int16_t)ey, (int16_t)(r * 0.2f), 2, f.bg);
        else cv->fillRoundRect((int16_t)(cx + s * ex - r * 0.07f), (int16_t)(ey - r * 0.14f), (int16_t)(r * 0.14f), (int16_t)(r * 0.28f), 3, f.bg);
    }
}

}  // namespace

const FaceDef FACE_BLOB = {"Blob", draw};
