// Renderer in Claude Code's visual language: a monospace terminal grid, the
// Claude Code theme colors, and its glyphs (✻ ⏺ ⎿ ❯, rounded dialog boxes,
// numbered option lists). The whole frame is drawn into
// an off-screen canvas and flushed at once.
#include "ui.h"

// U8g2lib.h must come first: Arduino_GFX enables its U8g2 font engine only
// when that header is available.
#include <U8g2lib.h>
#include <Arduino_GFX_Library.h>
#include <math.h>
#include <string.h>

#include "config.h"
#include "faces/face.h"
#include "text/text.h"

namespace {

// ---- display -----------------------------------------------------------------------
Arduino_DataBus *bus = new Arduino_ESP32LCD8(PIN_LCD_DC, PIN_LCD_CS, PIN_LCD_WR, PIN_LCD_RD, PIN_LCD_D[0],
                                             PIN_LCD_D[1], PIN_LCD_D[2], PIN_LCD_D[3], PIN_LCD_D[4], PIN_LCD_D[5],
                                             PIN_LCD_D[6], PIN_LCD_D[7]);
Arduino_GFX *panel = new Arduino_ST7789(bus, PIN_LCD_RST, 0, true, 170, 320, 35, 0, 35, 0);
Arduino_Canvas *cv = nullptr;
bool ready = false;

// ---- theme: Claude Code's terminal palette -----------------------------------------------

struct Theme {
    uint16_t bg, text, dim, faint, claude, permission, success, error, warning, info, selBg, purple, teal;
};
constexpr Theme DARK = {
    rgb(18, 18, 18),    rgb(255, 255, 255), rgb(153, 153, 153), rgb(68, 68, 68),
    rgb(215, 119, 87),  rgb(177, 185, 249), rgb(78, 186, 101),  rgb(255, 107, 128),
    rgb(255, 193, 7),   rgb(122, 180, 232), rgb(40, 40, 40),    rgb(190, 140, 255),
    rgb(70, 200, 185),
};
const Theme *T = &DARK;

uint16_t tone(Tone t) {
    switch (t) {
        case Tone::Ok: return T->success;
        case Tone::Warn: return T->permission;   // decisions use the permission-dialog color
        case Tone::Danger: return T->error;
        case Tone::Dim: return T->dim;
        case Tone::Info: return T->info;
        default: return T->claude;
    }
}

// ---- states ----
// The session states are the words the host sends (host/keypad/core/sessions.py PHASES;
// host/tests/test_states.py checks that this section uses no other).
const char *const PHASE_WORDS[] = {"idle", "thinking", "tool", "agent", "swarm", "background", "attention", "done", "error"};
// ---- end states ----

// Each state has its own color and its own shape (so it reads without the color, too).
uint16_t phaseColor(Phase p) {
    switch (p) {
        case Phase::Thinking: case Phase::Tool: return T->claude;
        case Phase::Agent: return T->info;
        case Phase::Swarm: return T->purple;
        case Phase::Background: return T->teal;
        case Phase::Attention: return T->warning;
        case Phase::Done: return T->success;
        case Phase::Error: return T->error;
        default: return T->dim;
    }
}

// ---- terminal grid ---------------------------------------------------------------------------
struct Font {
    const uint8_t *data;
    int8_t cw;       // cell width
    int8_t ascent;   // baseline offset within a row
    int8_t line;     // row pitch
};
const Font MONO = {u8g2_font_spleen8x16_mf, 8, 12, 16};
const Font SMALL = {u8g2_font_spleen6x12_mf, 6, 9, 12};

constexpr int16_t X0 = 4;        // left margin
constexpr int16_t COLS = 39;     // (320 - 2 * 4) / 8

// ---- text ----------------------------------------------------------------------------------
int measureWith(const Font &f, const char *s, size_t len) {
    static char tmp[1600];
    if (len >= sizeof(tmp)) len = sizeof(tmp) - 1;
    memcpy(tmp, s, len);
    tmp[len] = '\0';
    return utf8Length(tmp) * f.cw;   // monospace: cells x cell width
}

int measureCb(const char *s, size_t len, void *ctx) { return measureWith(*(const Font *)ctx, s, len); }

// One line at (x, top y). align 'L' | 'R' | 'C'.
int16_t drawLine(const Font &f, int16_t x, int16_t y, int16_t w, const char *s, size_t len, uint16_t color,
                 char align = 'L', bool bold = false) {
    static char line[512];
    if (len >= sizeof(line)) len = sizeof(line) - 1;
    memcpy(line, s, len);
    line[len] = '\0';
    int width = utf8Length(line) * f.cw;
    int16_t cx = align == 'R' ? x + w - width : align == 'C' ? x + (w - width) / 2 : x;
    cv->setFont(f.data);
    cv->setTextColor(color);
    cv->setCursor(cx, y + f.ascent);
    cv->print(line);
    if (bold) {   // terminal-style bold: overstrike one pixel to the right
        cv->setCursor(cx + 1, y + f.ascent);
        cv->print(line);
    }
    return cx + width;
}

int16_t text(const Font &f, int16_t x, int16_t y, const char *s, uint16_t color, bool bold = false) {
    return drawLine(f, x, y, 320, s, strlen(s), color, 'L', bold);
}

// Single line cut to `cells` with an ellipsis.
int16_t fit(const Font &f, int16_t x, int16_t y, int cells, const char *s, uint16_t color, bool bold = false) {
    static char buf[256];
    size_t len = strlen(s);
    int w = cells * f.cw;
    if (measureWith(f, s, len) <= w) return drawLine(f, x, y, w, s, len, color, 'L', bold);
    while (len > 0 && measureWith(f, s, len) + f.cw > w) {
        len--;
        while (len > 0 && ((unsigned char)s[len] & 0xC0) == 0x80) len--;
    }
    // Spleen has no U+2026: draw the ellipsis as three dots in one cell.
    snprintf(buf, sizeof(buf), "%.*s", (int)len, s);
    int16_t end = drawLine(f, x, y, w, buf, strlen(buf), color, 'L', bold);
    for (int i = 0; i < 3; i++) cv->fillRect(end + 1 + i * 2, y + f.ascent - 1, 1, 1, color);
    return end + f.cw;
}

TextLine lines[128];
// Wrapped paragraph in a box of `cells` x `rows`; returns rows drawn, *total all rows.
// diff: each line colored by its paragraph's first character, "+" added
// (green), "-" removed (red); the first paragraph (the file) dim.
int wrap(const Font &f, int16_t x, int16_t y, int cells, int rows, const char *s, uint16_t color, int skip = 0,
         int *total = nullptr, bool diff = false) {
    uint8_t n = textWrap(s, cells * f.cw, measureCb, (void *)&f, lines, 128);
    if (total) *total = n;
    int drawn = 0;
    uint16_t c = diff ? T->dim : color;
    for (int i = 0; i < n; i++) {
        if (diff) {
            int k = lines[i].start;
            while (k > 0 && s[k - 1] == ' ') k--;
            if (k > 0 && s[k - 1] == '\n') {   // a new paragraph: a diff line
                char m = s[lines[i].start];
                c = m == '+' ? T->success : m == '-' ? T->error : color;
            }
        }
        if (i < skip || drawn >= rows) continue;
        drawLine(f, x, y + drawn * f.line, cells * f.cw, s + lines[i].start, lines[i].len, c);
        drawn++;
    }
    return drawn;
}

// ---- Claude Code glyphs (drawn, so they are crisp at any font) -------------------------------------
// ⏺ record dot, centered in a text cell whose top is y
void gDot(int16_t x, int16_t y, uint16_t c) { cv->fillCircle(x + 3, y + 8, 3, c); }

// ⎿ result elbow
void gElbow(int16_t x, int16_t y, uint16_t c) {
    cv->drawFastVLine(x + 3, y + 1, 8, c);
    cv->drawFastHLine(x + 3, y + 8, 5, c);
}

// ❯ selection chevron
void gChevron(int16_t x, int16_t y, uint16_t c) {
    for (int t = 0; t < 2; t++) {
        cv->drawLine(x + 1 + t, y + 4, x + 5 + t, y + 8, c);
        cv->drawLine(x + 5 + t, y + 8, x + 1 + t, y + 12, c);
    }
}

// ✻ Claude's asterisk; `phase` animates it like the Claude Code spinner (· ✢ ✳ ✶ ✻ ✽).
void gStar(int16_t x, int16_t y, uint16_t c, int phase = 4) {
    static const int8_t R[] = {1, 2, 3, 4, 4, 3, 2, 1};
    int r = R[phase & 7];
    int16_t cx = x + 3, cy = y + 8;
    static const int8_t DX[] = {0, 3, 3, 0, -3, -3}, DY[] = {-4, -2, 2, 4, 2, -2};
    for (int i = 0; i < 6; i++) cv->drawLine(cx, cy, cx + DX[i] * r / 4, cy + DY[i] * r / 4, c);
    cv->fillRect(cx - (r > 2), cy - (r > 2), 1 + 2 * (r > 2), 1 + 2 * (r > 2), c);
}

// ✓ inside a [ ] checkbox cell
void gCheck(int16_t x, int16_t y, uint16_t c) {
    cv->drawLine(x + 1, y + 8, x + 3, y + 10, c);
    cv->drawLine(x + 3, y + 10, x + 7, y + 5, c);
    cv->drawLine(x + 1, y + 9, x + 3, y + 11, c);
    cv->drawLine(x + 3, y + 11, x + 7, y + 6, c);
}

// Rounded dialog box (╭─╮ │ │ ╰─╯)
void box(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t c) { cv->drawRoundRect(x, y, w, h, 6, c); }

void rule(int16_t y, uint16_t c) { cv->drawFastHLine(X0, y, 320 - 2 * X0, c); }

// ---- status bar icons -----------------------------------------------------------------------------
void battery(int16_t x, int16_t y, int pct) {   // 16x8
    cv->drawRect(x, y, 14, 8, T->dim);
    cv->fillRect(x + 14, y + 2, 2, 4, T->dim);
    uint16_t c = pct <= 15 ? T->error : pct <= 30 ? T->warning : T->dim;
    cv->fillRect(x + 2, y + 2, (10 * pct + 50) / 100, 4, c);
}

// Wi-Fi signal bars (11x9). Bright = connected (and the PC talks over it),
// dim = connected but idle / joining, red = can't join.
void wifiBars(int16_t x, int16_t y, const Model &m) {
    int bars = m.wifi != WifiState::Up ? 3 : m.rssi > -60 ? 3 : m.rssi > -72 ? 2 : 1;
    uint16_t on = m.wifi == WifiState::Failed ? T->error
                  : m.wifi == WifiState::Up   ? (m.wifiHost ? T->text : T->dim)
                                              : T->faint;
    for (int i = 0; i < 3; i++) {
        int h = 3 + i * 3;
        cv->fillRect(x + i * 4, y + 9 - h, 3, h, i < bars ? on : T->faint);
    }
    if (m.wifi == WifiState::Failed) {   // small x over the bars
        cv->drawLine(x + 1, y, x + 5, y + 4, T->error);
        cv->drawLine(x + 5, y, x + 1, y + 4, T->error);
    }
}

// Right-aligned indicators: [wifi bars] [battery]. Returns the x where they start.
int16_t indicators(const Model &m, int16_t y) {
    int16_t x = 320 - X0;
    if (m.battery >= 0) {
        x -= 16;
        battery(x, y + 4, m.battery);
        x -= 6;
    }
    if (m.wifi != WifiState::Off) {
        x -= 11;
        wifiBars(x, y + 3, m);
        x -= 6;
    }
    return x;
}

void fmtElapsed(char *out, size_t n, uint32_t ms) {
    uint32_t s = ms / 1000;
    if (s < 60) snprintf(out, n, "%us", (unsigned)s);
    else if (s < 3600) snprintf(out, n, "%um %us", (unsigned)(s / 60), (unsigned)(s % 60));
    else snprintf(out, n, "%uh %um", (unsigned)(s / 3600), (unsigned)(s / 60 % 60));
}

// Bottom hint line in the dim style, or a toast / sent note.
void hintLine(const Model &m, const char *hint) {
    int16_t y = 170 - SMALL.line - 2;
    uint32_t now = millis();
    if (m.sentUntil && (int32_t)(m.sentUntil - now) > 0) {
        gElbow(X0, y - 3, T->dim);
        fit(SMALL, X0 + 12, y, 50, m.sent, T->success);
        return;
    }
    if (m.toastUntil && (int32_t)(m.toastUntil - now) > 0) {
        gElbow(X0, y - 3, T->dim);
        // tone(Warn) is the permission-dialog color; a warning note is amber
        fit(SMALL, X0 + 12, y, 50, m.toast, m.toastTone == Tone::Warn ? T->warning : tone(m.toastTone));
        return;
    }
    if (hint) fit(SMALL, X0 + 2, y, 51, hint, T->dim);
}

// Small solid triangle (5 px), pointing up or down: "more above / below".
void gTri(int16_t x, int16_t y, bool up, uint16_t c) {
    for (int i = 0; i < 3; i++) cv->drawFastHLine(x + i, up ? y + 2 - i : y + i, 5 - 2 * i, c);   // widest row at the base
}

// ⏵ (one of the "⏵⏵ accept edits on" pair), 4x7 px
void gPlay(int16_t x, int16_t y, uint16_t c) {
    for (int i = 0; i < 4; i++) cv->drawFastVLine(x + i, y + i, 7 - 2 * i, c);
}

uint16_t modeColor(const char *mode) {
    if (!strcmp(mode, "default")) return T->dim;   // manual: every action asks
    if (!strcmp(mode, "plan")) return T->info;
    if (!strcmp(mode, "bypassPermissions")) return T->error;
    return T->permission;   // acceptEdits, auto, dontAsk
}

// What Claude Code's status line says; a mode this firmware doesn't know is shown as sent.
const char *modeLabel(const char *mode) {
    if (!mode[0]) return nullptr;
    if (!strcmp(mode, "default")) return "manual";
    if (!strcmp(mode, "acceptEdits")) return "accept edits on";
    if (!strcmp(mode, "plan")) return "plan mode on";
    if (!strcmp(mode, "auto")) return "auto mode on";
    if (!strcmp(mode, "dontAsk")) return "don't ask on";
    if (!strcmp(mode, "bypassPermissions")) return "bypass permissions on";
    return mode;
}

// A note (the last press, or a toast) replaces the hint line for a moment.
bool noteActive(const Model &m) {
    uint32_t now = millis();
    return (m.sentUntil && (int32_t)(m.sentUntil - now) > 0) || (m.toastUntil && (int32_t)(m.toastUntil - now) > 0);
}

// ---- screens ------------------------------------------------------------------------------------
void drawBoot() {
    box(X0, 36, 320 - 2 * X0, 70, T->claude);
    gStar(X0 + 14, 52, T->claude, (millis() / 120) & 7);
    text(MONO, X0 + 30, 52, "Welcome to", T->text);
    text(MONO, X0 + 30 + 11 * MONO.cw, 52, "Keypad", T->text, true);
    text(MONO, X0 + 30, 72, "for Claude Code", T->dim);
    char v[40];
    snprintf(v, sizeof(v), "v%s", KEYPAD_FW_VERSION);
    drawLine(SMALL, 0, 120, 320, v, strlen(v), T->dim, 'C');
}

void drawWaiting(const Model &m) {
    int16_t w = 320 - 2 * X0;
    box(X0, 4, w, 118, T->claude);
    int16_t x = X0 + 12, y = 14;
    gStar(x, y, T->claude, 4);
    fit(MONO, x + 2 * MONO.cw, y, 30, m.name, T->text, true);
    y += 24;
    gStar(x, y, T->claude, (millis() / 150) & 7);
    text(MONO, x + 2 * MONO.cw, y, "Waiting for your computer", T->claude);
    y += 22;
    char line[96];
    if (!m.paired) {
        wrap(MONO, x + 2 * MONO.cw, y, 34, 3, "Connect with USB, then add it from the Keypad app to set up Wi-Fi.", T->dim);
    } else {
        switch (m.wifi) {
            case WifiState::Up: snprintf(line, sizeof(line), "wifi  %s  %s", m.ssid, m.ip); break;
            case WifiState::Connecting: snprintf(line, sizeof(line), "wifi  joining %s", m.ssid); break;
            case WifiState::Failed: snprintf(line, sizeof(line), "wifi  can't join %s", m.ssid); break;
            default: snprintf(line, sizeof(line), "wifi  not set up"); break;
        }
        gElbow(x, y, T->dim);
        fit(MONO, x + 2 * MONO.cw, y, 34, line, m.wifi == WifiState::Failed ? T->error : T->dim);
        gElbow(x, y + 18, T->dim);
        if (m.lastHostAt) {   // it was here: say how long ago
            uint32_t s = (millis() - m.lastHostAt) / 1000;
            if (s < 90) snprintf(line, sizeof(line), "last seen %us ago, app running?", (unsigned)s);
            else if (s < 5400) snprintf(line, sizeof(line), "last seen %um ago, app running?", (unsigned)((s + 30) / 60));
            else snprintf(line, sizeof(line), "last seen %uh ago, app running?", (unsigned)((s + 1800) / 3600));
            text(MONO, x + 2 * MONO.cw, y + 18, line, T->dim);
        } else {
            text(MONO, x + 2 * MONO.cw, y + 18, "is the Keypad app running?", T->dim);
        }
    }
    snprintf(line, sizeof(line), "%s  v%s", m.id, KEYPAD_FW_VERSION);
    indicators(m, 128);
    text(SMALL, X0 + 2, 132, line, T->dim);
    hintLine(m, nullptr);
}

// Small-font variants of the transcript glyphs (rows of SMALL.line px).
void gDotS(int16_t x, int16_t y, uint16_t c) { cv->fillCircle(x + 2, y + 6, 2, c); }
void gElbowS(int16_t x, int16_t y, uint16_t c) {
    cv->drawFastVLine(x + 2, y, 6, c);
    cv->drawFastHLine(x + 2, y + 6, 4, c);
}

// ---- the transcript, wrapped once per change ----------------------------------------
// Rows of the wrapped transcript; flags: 1 bold, 2 code and 4 dim at the row's
// start (the style markers carry over line breaks), 8 the entry's first row.
struct Row {
    uint8_t e;
    uint8_t flags;
    uint16_t start, len;
};
constexpr int MAX_ROWS = 1024;
constexpr int LOG_CELLS = (320 - 2 * X0) / 6 - 2;   // text after the 2-cell gutter
Row rowsBuf[MAX_ROWS];
int nRows = 0;
uint16_t wrappedVer = 0xFFFF;

// Width of text, not counting the style markers.
int measureRich(const char *s, size_t len, void *ctx) {
    static char tmp[1024];
    size_t n = 0;
    for (size_t i = 0; i < len && n < sizeof(tmp) - 1; i++)
        if (!isMark(s[i])) tmp[n++] = s[i];
    return measureWith(*(const Font *)ctx, tmp, n);
}

void rewrap(const StatusModel &st) {
    static TextLine wl[255];
    nRows = 0;
    for (int i = 0; i < st.nLog; i++) {
        const char *t = st.logText + st.log[i].off;
        uint8_t n = textWrap(t, LOG_CELLS * SMALL.cw, measureRich, (void *)&SMALL, wl, 255);
        uint8_t style = 0;
        uint16_t pos = 0;
        for (int l = 0; l < n; l++) {
            for (; pos < wl[l].start; pos++) {
                if (isMark(t[pos])) style ^= 1 << (t[pos] - MARK_BOLD);
            }
            if (nRows == MAX_ROWS) {   // keep the newest rows
                memmove(rowsBuf, rowsBuf + 256, (MAX_ROWS - 256) * sizeof(Row));
                nRows -= 256;
            }
            rowsBuf[nRows++] = {(uint8_t)i, (uint8_t)(style | (l == 0 ? 8 : 0)), wl[l].start, wl[l].len};
        }
    }
    wrappedVer = st.logVer;
}

// One row with its styles: bold (headings, **bold**), code (`code`, code blocks) and dim (italics, quotes).
void drawRich(const Font &f, int16_t x, int16_t y, int16_t w, const char *s, size_t len, uint16_t base, uint8_t style) {
    size_t i = 0;
    while (i < len) {
        size_t j = i;
        while (j < len && !isMark(s[j])) j++;
        if (j > i) x = drawLine(f, x, y, w, s + i, j - i, (style & 2) ? T->permission : (style & 4) ? T->dim : base, 'L', style & 1);
        if (j < len) style ^= 1 << (s[j] - MARK_BOLD);
        i = j + 1;
    }
}

int transcriptRows(const StatusModel &st) {
    if (wrappedVer != st.logVer) rewrap(st);
    return nRows;
}

// The selected session's transcript, newest at the bottom, the way the
// terminal shows it:   > prompt   ⏺ Claude's text   ⏺ Tool(args)   ⎿ result
// `skip` rows at the bottom are scrolled away (back in time). Returns the
// total number of rows, so the caller knows how far it can scroll.
int drawTranscript(const StatusModel &st, int16_t top, int16_t bottom, int skip) {
    const Font &f = SMALL;
    int total = transcriptRows(st);
    int rows = (bottom - top) / f.line;
    int last = total - skip;
    int first = last - rows > 0 ? last - rows : 0;
    int16_t y = top + (rows - (last - first)) * f.line;   // short transcripts sit at the bottom
    for (int r = first; r < last; r++, y += f.line) {
        const Row &w = rowsBuf[r];
        const LogEntry &e = st.log[w.e];
        const char *t = st.logText + e.off;
        uint16_t c = T->text, mark = T->text;
        if (e.k == 'u') c = mark = T->dim;
        else if (e.k == 't') mark = T->success;
        else if (e.k == 'r') c = mark = !strncmp(t, "Error", 5) || !strncmp(t, "Denied", 6) ? T->error : T->dim;
        drawRich(f, X0 + 2 * f.cw, y, LOG_CELLS * f.cw, t + w.start, w.len, c, w.flags & 7);
        if (!(w.flags & 8)) continue;
        if (e.k == 'u') text(f, X0, y, ">", T->dim);
        else if (e.k == 'r') gElbowS(X0, y, mark);
        else gDotS(X0, y, mark);
    }
    return total;
}

// ---- the shown session's icon: a face (faces/) plus what every face shares --------------------------
// A round badge at (x, y) with a mark inside: '!' needs you, 'v' finished, 'x' failed.
void badge(int16_t x, int16_t y, int16_t r, uint16_t c, char mark) {
    cv->fillCircle(x, y, r, c);
    cv->drawCircle(x, y, r + 1, T->bg);
    uint16_t k = T->bg;
    if (mark == '!') {
        cv->fillRect(x - 1, y - r + 4, 3, r + 1, k);
        cv->fillRect(x - 1, y + r - 6, 3, 3, k);
    } else if (mark == 'v') {
        for (int d = 0; d < 2; d++) {
            cv->drawLine(x - r / 2, y + d, x - 1, y + r / 2 + d - 1, k);
            cv->drawLine(x - 1, y + r / 2 + d - 1, x + r / 2 + 1, y - r / 2 + d, k);
        }
    } else if (mark == 'x') {
        for (int d = -1; d <= 1; d++) {
            cv->drawLine(x - r / 2 + d, y - r / 2, x + r / 2 + d, y + r / 2, k);
            cv->drawLine(x + r / 2 + d, y - r / 2, x - r / 2 + d, y + r / 2, k);
        }
    }
}

float energy(Phase p) {
    switch (p) {
        case Phase::Thinking: return 0.6f;
        case Phase::Tool: return 1.0f;
        case Phase::Agent: return 0.7f;
        case Phase::Swarm: return 0.9f;
        case Phase::Background: return 0.3f;
        default: return 0;
    }
}

uint8_t curFace = 0;

// The big icon of the shown session: the face draws the body in the state color; on top,
//   tool        three dots circling          agent / swarm  one small spark per subagent orbiting
//   background  a ring spreading out          attention      blinking, "!" badge
//   done        "v" badge                      error          "x" badge
void stateIcon(const SessionInfo &x, int16_t cx, int16_t cy, float r = 30) {
    float t = millis() / 1000.0f, e = energy(x.phase);
    uint16_t c = phaseColor(x.phase);
    int16_t bo = (int16_t)(r * 0.95f), br = (int16_t)(r / 3);
    int16_t bx = cx + bo, byUp = cy - bo, byDn = cy + bo;
    const FaceDef &face = faceAt(curFace);
    if (x.phase == Phase::Background && !face.ownMotion) {
        float k = fmodf(t, 1.8f) / 1.8f;
        cv->drawCircle(cx, cy, (int16_t)(r * (0.8f + k * 0.7f)), k < 0.6f ? c : T->faint);
    }
    if (x.phase == Phase::Attention && !face.steadyColor && ((millis() / 450) & 1)) c = T->dim;
    face.draw({cv, (float)cx, (float)cy, r, t, e, x.phase, c, T->bg, T->text, T->faint,
               x.phase == Phase::Error && !strncmp(x.title, "Usage limit", 11), x.sub});
    if (x.phase == Phase::Tool && !face.ownMotion)
        for (int i = 0; i < 3; i++) {
            float a = -t * 3 + i * TAU / 3;
            cv->fillCircle(cx + (int16_t)(cosf(a) * r * 1.35f), cy + (int16_t)(sinf(a) * r * 1.1f), (int16_t)(r / 12) + 1, c);
        }
    if ((x.phase == Phase::Agent || x.phase == Phase::Swarm) && !face.ownMotion) {
        int n = x.phase == Phase::Agent ? 1 : x.sub > 6 ? 6 : x.sub < 2 ? 2 : x.sub;
        for (int i = 0; i < n; i++) {
            float a = t * 2.2f + i * TAU / n;
            faceSpark(cv, cx + cosf(a) * r * 1.4f, cy + sinf(a) * r * 1.05f, r / 6, -t * 3, c);
        }
    }
    if (face.ownMotion && r >= 40) bx = cx + (int16_t)(r * 2.1f), byUp = byDn = cy + (int16_t)(r * 0.9f);   // a full-screen face: out to the side
    else if (face.ownMotion) bx = cx + 44, byUp = cy - 30, byDn = cy + 30;   // the card: inside the left panel
    if (x.phase == Phase::Attention) badge(bx, byUp, br, T->warning, '!');
    else if (x.phase == Phase::Done) badge(bx, byDn, br, T->success, 'v');
    else if (x.phase == Phase::Error) badge(bx, byDn, br, T->error, 'x');
}

// No sessions: the chosen face, idle and faint.
void emptyIcon(int16_t cx, int16_t cy, float r) {
    if (curFace == 0) { faceSpark(cv, cx, cy, r, 0.13f, T->faint); return; }
    faceAt(curFace).draw({cv, (float)cx, (float)cy, r, millis() / 1000.0f, 0, Phase::Idle, T->faint, T->bg, T->text,
                          T->faint, false, 0});
}

// The small icon of a session in the strip.
void miniIcon(const SessionInfo &x, int16_t cx, int16_t cy) {
    float t = millis() / 1000.0f;
    uint16_t c = phaseColor(x.phase);
    bool busy = x.phase == Phase::Thinking || x.phase == Phase::Tool || x.phase == Phase::Agent || x.phase == Phase::Swarm;
    if (x.phase == Phase::Attention && ((millis() / 450) & 1)) c = T->faint;
    if (curFace == 0)
        faceSpark(cv, cx, cy, x.phase == Phase::Done ? 6 + sinf(t * 3) * 0.6f : 6, busy ? t * 1.2f : 0.13f, c);
    else   // the chosen face, small and still
        faceAt(curFace).draw({cv, (float)cx, (float)cy, 7, 0, 0, Phase::Idle, c, T->bg, T->text, T->faint, false, 0});
    if (x.phase == Phase::Swarm || x.phase == Phase::Agent) cv->fillCircle(cx + 7, cy - 6, 2, c);
    if (x.phase == Phase::Background) cv->drawCircle(cx, cy, 8, T->faint);
    if (x.phase == Phase::Done) cv->fillCircle(cx + 7, cy + 6, 2, c);
    if (x.phase == Phase::Error) cv->drawLine(cx + 5, cy + 4, cx + 9, cy + 8, c);
}

// What the session is doing, in a word or two.
void phaseText(const SessionInfo &x, char *out, size_t n) {
    switch (x.phase) {
        case Phase::Idle: snprintf(out, n, "Idle"); break;
        case Phase::Thinking: snprintf(out, n, "Thinking"); break;
        case Phase::Tool: snprintf(out, n, "%s", x.title[0] ? x.title : "Working"); break;
        case Phase::Agent: snprintf(out, n, "1 agent working"); break;
        case Phase::Swarm: snprintf(out, n, "%u agents working", x.sub); break;
        case Phase::Background: snprintf(out, n, x.bg > 1 ? "%u jobs in background" : "Background job", x.bg); break;
        case Phase::Attention: snprintf(out, n, "%s", x.title[0] ? x.title : "Needs you"); break;
        case Phase::Done: snprintf(out, n, "Finished"); break;
        case Phase::Error: snprintf(out, n, "%s", !strncmp(x.title, "Usage limit", 11) ? "Usage limit" : "Error"); break;
    }
}

// A permission request the keypad may answer.
bool asking(const SessionInfo &x) { return x.ask[0] && x.phase == Phase::Attention; }

// The answer keys of a permission request, centered in [x, x + w) on the row at y: [7 Allow] [5 Deny].
void askBar(int16_t x, int16_t w, int16_t y) {
    const int16_t bw = 84, gap = 12, h = 20;
    int16_t x0 = x + (w - 2 * bw - gap) / 2;
    const struct { const char *key, *word; uint16_t c; } b[2] = {{"7", "Allow", T->success}, {"5", "Deny", T->error}};
    for (int i = 0; i < 2; i++) {
        int16_t bx = x0 + i * (bw + gap);
        cv->drawRoundRect(bx, y, bw, h, 6, b[i].c);
        cv->fillRoundRect(bx + 3, y + 3, 16, h - 6, 3, b[i].c);
        text(MONO, bx + 7, y + 2, b[i].key, T->bg, true);
        text(MONO, bx + 26, y + 2, b[i].word, T->text, true);
    }
}

bool busyPhase(Phase p) { return p == Phase::Thinking || p == Phase::Tool || p == Phase::Agent || p == Phase::Swarm; }

// The strip along the top: the sessions in key order, packed to the left, each with its key number;
// the shown one underlined.
void drawStrip(const Model &m) {
    const StatusModel &st = m.status;
    uint32_t now = millis();
    int16_t x = X0;
    for (int slot = 0; slot < MAX_SESSIONS; slot++) {
        int idx = -1;
        for (uint8_t i = 0; i < st.n; i++) if (st.s[i].slot == slot) idx = i;
        if (idx < 0) continue;
        const SessionInfo &s = st.s[idx];
        char num[2] = {(char)('1' + slot), 0};
        text(SMALL, x, 6, num, idx == m.view ? T->text : T->dim);
        if (now - s.activeAt < 1500 && idx != m.view) cv->drawCircle(x + 14, 11, 9, T->faint);   // just did something
        miniIcon(s, x + 14, 11);
        if (idx == m.view) cv->fillRect(x, 23, 25, 2, phaseColor(s.phase));
        x += 32;
    }
    indicators(m, 3);
    rule(26, T->faint);
}

void drawHome(Model &m) {
    const StatusModel &st = m.status;
    drawStrip(m);
    const SessionInfo *s = m.view >= 0 && m.view < st.n ? &st.s[m.view] : nullptr;
    if (!s) {
        emptyIcon(58, 88, 28);
        text(MONO, 118, 64, "No Claude Code", T->text, true);
        text(MONO, 118, 82, "sessions", T->text, true);
        text(SMALL, 118, 106, "start claude in a project", T->dim);
        hintLine(m, nullptr);
        return;
    }
    uint32_t now = millis();
    uint16_t c = phaseColor(s->phase);
    if (now - m.switchedAt < FLASH_MS && ((now - m.switchedAt) / 120) % 2 == 0)   // just came to the front
        cv->drawRoundRect(1, 29, 318, 120, 8, c);
    stateIcon(*s, 58, 88);

    const int16_t tx = 118;
    const int cells = (320 - X0 - tx) / MONO.cw, small = (320 - X0 - tx) / SMALL.cw;
    fit(MONO, tx, 32, cells, s->name[0] ? s->name : s->project[0] ? s->project : s->id, T->text, true);
    char line[96];
    const char *mode = modeLabel(s->mode);
    snprintf(line, sizeof(line), "%s%s%s", s->name[0] ? s->project : "", s->name[0] && mode ? "  " : "", mode ? mode : "");
    if (line[0]) fit(SMALL, tx, 51, small, line, T->dim);
    phaseText(*s, line, sizeof(line));
    fit(MONO, tx, 66, cells, line, c, true);
    if (s->detail[0]) wrap(SMALL, tx, 86, small, 3, s->detail, T->text);

    char el[16];
    if (busyPhase(s->phase)) {
        fmtElapsed(el, sizeof(el), now - s->startedAt);
        snprintf(line, sizeof(line), "for %s", el);
    } else if (s->phase == Phase::Attention) {
        fmtElapsed(el, sizeof(el), now - s->activeAt);
        snprintf(line, sizeof(line), "waiting %s", el);
    } else if (s->phase == Phase::Done || s->phase == Phase::Error) {
        fmtElapsed(el, sizeof(el), now - s->activeAt);
        snprintf(line, sizeof(line), "%s ago", el);
    } else {
        line[0] = '\0';
    }
    if (s->bg && s->phase != Phase::Background) {
        size_t k = strlen(line);
        snprintf(line + k, sizeof(line) - k, "%s%u in background", k ? "  " : "", s->bg);
    }
    if (asking(*s) && !noteActive(m)) {
        if (line[0]) fit(SMALL, tx, 124, small, line, T->dim);
        askBar(tx, 320 - X0 - tx, 144);
        return;
    }
    if (line[0]) fit(SMALL, tx, 132, small, line, T->dim);
    hintLine(m, "1-8 or knob: switch  press: go to tab  hold: log");   // card face
}

// The default face: the shown session's icon fills the screen; a line of dots (one per key) along the top
// says how the others are doing, and one line at the bottom names it.
// The preview (a "demo" message): every state in turn, then tired (out of usage), 4 s each.
bool demoActive(const Model &m) { return m.demoUntil && (int32_t)(millis() - m.demoUntil) < 0; }

SessionInfo demoSession(const Model &m, const SessionInfo *real) {
    SessionInfo x = real ? *real : SessionInfo{};
    if (!real) strlcpy(x.project, "preview", sizeof(x.project));
    constexpr int N = sizeof(PHASE_WORDS) / sizeof(PHASE_WORDS[0]) + 1;
    int i = (int)((millis() - m.demoAt) / 4000) % N;
    x.phase = i < N - 1 ? (Phase)i : Phase::Error;
    strlcpy(x.title, i == N - 1 ? "Usage limit" : "Preview", sizeof(x.title));
    x.sub = 3;
    x.bg = 2;
    x.activeAt = millis();
    if (x.phase == Phase::Attention) {   // how a permission request looks (the keys still end the preview)
        strlcpy(x.title, "Permission", sizeof(x.title));
        strlcpy(x.detail, "Bash: npm test", sizeof(x.detail));
        strlcpy(x.ask, "demo", sizeof(x.ask));
    } else {
        x.ask[0] = '\0';
    }
    return x;
}

void drawIconFace(Model &m) {
    const StatusModel &st = m.status;
    const SessionInfo *s = m.view >= 0 && m.view < st.n ? &st.s[m.view] : nullptr;
    SessionInfo demo;
    if (demoActive(m)) {
        demo = demoSession(m, s);
        s = &demo;
    }
    if (!s) {
        emptyIcon(160, 78, 48);
        drawLine(SMALL, 0, 150, 320, "no Claude Code sessions", 23, T->dim, 'C');
        return;
    }
    uint32_t now = millis();
    uint16_t c = phaseColor(s->phase);
    if (now - m.switchedAt < FLASH_MS && ((now - m.switchedAt) / 120) % 2 == 0)   // just came to the front
        cv->drawRoundRect(1, 1, 318, 168, 10, c);
    bool ask = asking(*s);
    if (ask) stateIcon(*s, 160, 58, 40);   // smaller: the request and its answer keys go under it
    else stateIcon(*s, 160, 76, 52);
    for (uint8_t i = 0; i < st.n; i++) {   // every session, in key order, packed to the left
        const SessionInfo &o = st.s[i];
        int rank = 0;
        for (uint8_t j = 0; j < st.n; j++) rank += st.s[j].slot < o.slot;
        int16_t x = 8 + rank * 10, y = 8;
        bool blink = o.phase == Phase::Attention && ((now / 450) & 1);
        if ((int8_t)i == m.view) cv->drawCircle(x, y, 4, phaseColor(o.phase));
        else if (o.phase != Phase::Idle) cv->fillCircle(x, y, 3, blink ? T->faint : phaseColor(o.phase));
        else cv->fillCircle(x, y, 1, T->dim);
    }
    if (noteActive(m)) {
        hintLine(m, nullptr);
        return;
    }
    if (ask) {
        const char *what = s->detail[0] ? s->detail : s->title;
        int16_t w = utf8Length(what) * SMALL.cw;
        if (w > 312) w = 312;
        fit(SMALL, (320 - w) / 2, 104, 52, what, T->text);
        askBar(0, 320, 122);
    }
    char line[96], what[48];
    phaseText(*s, what, sizeof(what));
    snprintf(line, sizeof(line), "%d  %s  %s", s->slot + 1, s->project[0] ? s->project : s->name[0] ? s->name : s->id, what);
    int16_t w = utf8Length(line) * SMALL.cw;
    if (w > 312) w = 312;
    fit(SMALL, (320 - w) / 2, 154, 52, line, c);
}

// Transcript screen: the shown session's conversation, the way the terminal shows it.
void drawDetail(Model &m) {
    const StatusModel &st = m.status;
    const SessionInfo *s = m.view >= 0 && m.view < st.n ? &st.s[m.view] : nullptr;
    int16_t right = indicators(m, 3);
    if (s) {
        miniIcon(*s, X0 + 7, 11);
        int cells = (right - 8 - (X0 + 20)) / MONO.cw;
        fit(MONO, X0 + 20, 3, cells, s->name[0] ? s->name : s->project[0] ? s->project : s->id, T->text, true);
    }
    rule(22, T->faint);
    int16_t bottom = 154;
    m.logMax = 0;
    if (!st.nLog) {
        text(SMALL, X0, 30, "Nothing in the transcript yet", T->dim);
    } else {
        int rows = (bottom - 26) / SMALL.line;
        static int lastTotal = -1;
        static char lastSel[sizeof(st.sel)] = "";
        int total = transcriptRows(st);
        if (m.logScroll > 0 && lastTotal >= 0 && total > lastTotal && !strcmp(lastSel, st.sel))
            m.logScroll += total - lastTotal;   // scrolled back, new lines must not move what you are reading
        lastTotal = total;
        strlcpy(lastSel, st.sel, sizeof(lastSel));
        m.logMax = (int16_t)(total > rows ? total - (rows - 1) : 0);
        if (m.logScroll > m.logMax) m.logScroll = m.logMax;
        if (m.logScroll > 0) bottom -= SMALL.line;
        drawTranscript(st, 26, bottom, m.logScroll);
        if (m.logScroll > 0) {
            char more[48];
            snprintf(more, sizeof(more), "%d newer  (5: jump to latest)", m.logScroll);
            gTri(X0, bottom + 4, false, T->dim);
            text(SMALL, X0 + 2 * SMALL.cw, bottom + 1, more, T->dim);
        }
    }
    hintLine(m, "knob scroll  5 back  7 go to tab  1 dim  8 alert");
}

void drawOta(const Model &m) {
    int16_t y = 50;
    gStar(X0 + 10, y, T->claude, (millis() / 120) & 7);
    char line[48];
    snprintf(line, sizeof(line), "Updating firmware... %d%%", m.otaPct);
    text(MONO, X0 + 10 + 2 * MONO.cw, y, line, T->claude);
    int16_t w = 320 - 2 * X0 - 20;
    cv->fillRect(X0 + 10, y + 28, w, 6, T->selBg);
    cv->fillRect(X0 + 10, y + 28, w * m.otaPct / 100, 6, T->claude);
    gElbow(X0 + 10, y + 44, T->dim);
    text(MONO, X0 + 10 + 2 * MONO.cw, y + 44, "keep it connected", T->dim);
}

}  // namespace

void uiBegin() {
    pinMode(PIN_LCD_POWER, OUTPUT);
    digitalWrite(PIN_LCD_POWER, HIGH);
    ledcAttach(PIN_LCD_BL, 2000, 8);
    ledcWrite(PIN_LCD_BL, 0);
    cv = new Arduino_Canvas(SCREEN_W, SCREEN_H, panel);
    ready = cv->begin();
    panel->setRotation(1);   // landscape; the canvas is already 320x170
    if (!ready) return;
    cv->setUTF8Print(true);
    cv->setTextWrap(false);
    cv->fillScreen(DARK.bg);
    cv->flush();
}

void uiBrightness(uint8_t pct) {
    if (pct > 100) pct = 100;
    ledcWrite(PIN_LCD_BL, (uint32_t)pct * 255 / 100);
}

Phase uiPhase(const char *s) {
    for (uint8_t i = 0; i < sizeof(PHASE_WORDS) / sizeof(PHASE_WORDS[0]); i++)
        if (!strcmp(s, PHASE_WORDS[i])) return (Phase)i;
    return Phase::Idle;   // a word this firmware does not know
}

bool uiAnimating(const Model &m) {
    if (m.mode == Mode::Boot || m.mode == Mode::Waiting || m.mode == Mode::Ota) return true;
    if (m.mode == Mode::Home && demoActive(m)) return true;
    if (m.mode != Mode::Home || m.status.n == 0 || m.dimmed) return false;
    if (millis() - m.switchedAt < FLASH_MS) return true;
    if (faceAt(m.face).ownMotion) return true;   // a face that is always moving (idle too)
    for (uint8_t i = 0; i < m.status.n; i++)   // anything moving on screen: the big icon, the strip
        if (m.status.s[i].phase != Phase::Idle || millis() - m.status.s[i].activeAt < 2000) return true;
    return false;
}

void uiRender(Model &m) {
    if (!ready) return;
    curFace = m.face;
    cv->fillScreen(T->bg);
    switch (m.mode) {
        case Mode::Boot: drawBoot(); break;
        case Mode::Waiting: drawWaiting(m); break;
        case Mode::Home:
            if (m.card) drawHome(m);
            else drawIconFace(m);
            break;
        case Mode::Detail: drawDetail(m); break;
        case Mode::Ota: drawOta(m); break;
    }
    cv->flush();
}
