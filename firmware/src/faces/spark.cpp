// Face: Claude's spark (the default).
#include "face.h"

#include <math.h>

namespace {

// Claude's starburst: turns and breathes faster the busier the session is.
void draw(const FaceFrame &f) {
    float t = f.t, e = f.e;
    switch (f.phase) {
        case Phase::Idle: faceSpark(f.g, f.cx, f.cy, f.r * (0.96f + 0.04f * sinf(t * 1.6f)), 0.13f, f.c); break;
        case Phase::Done: faceSpark(f.g, f.cx, f.cy, f.r * (1 + 0.05f * sinf(t * 3)), 0.13f, f.c); break;
        case Phase::Attention:
        case Phase::Error: faceSpark(f.g, f.cx, f.cy, f.r, 0.13f, f.c); break;
        default: faceSpark(f.g, f.cx, f.cy, f.r * (1 - e * 0.15f), t * (0.35f + e * 1.5f), f.c, e, t); break;
    }
}

}  // namespace

const FaceDef FACE_SPARK = {"Spark", draw};
