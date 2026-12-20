// App logic: host messages -> model, key presses -> host messages. The keypad
// shows sessions, asks the host to bring one's terminal to the front, and answers
// a permission request yes (7) or no (5) when the host offers one.
#include "app.h"

#include <Arduino.h>
#include <ArduinoJson.h>
#include <stdarg.h>
#include <string.h>

#include "config.h"
#include "crypto.h"
#include "input.h"
#include "link.h"
#include "model.h"
#include "sound.h"
#include "faces/face.h"
#include "mem.h"
#include "ota.h"
#include "power.h"
#include "store.h"
#include "text/text.h"
#include "ui.h"

Model model;

namespace {

Stored stored;
bool dirty = true;

// The host talks to us over Wi-Fi. USB is only for setup: it answers hello and
// accepts provision / unpair, nothing else (see proto/PROTOCOL.md).
struct HostState {
    bool greeted;        // the host's hello arrived on the Wi-Fi link
    uint32_t lastRx;     // last valid host message
};
HostState host;

uint32_t bootAt = 0;
uint32_t lastBattery = 0;

void markDirty() { dirty = true; }

void wake() {
    model.lastActivity = millis();
    if (model.dimmed) {
        model.dimmed = false;
        markDirty();
    }
}

// A key or knob turn: true if it only woke a dim screen (then it does nothing else).
bool wakeOnly() {
    bool was = model.dimmed;
    wake();
    return was;
}

// ---- sending ----------------------------------------------------------------------

void sendTo(Src src, JsonDocument &doc) {
    char out[1024];
    size_t n = serializeJson(doc, out, sizeof(out));
    if (n > 0 && n < sizeof(out)) linkSend(src, out, n);
}

void sendHost(JsonDocument &doc) {
    if (host.greeted) sendTo(Src::Net, doc);
}

const char *wifiName(WifiState w) {
    switch (w) {
        case WifiState::Up: return "up";
        case WifiState::Connecting: return "connecting";
        case WifiState::Failed: return "fail";
        default: return "off";
    }
}

void sendHello(Src src) {
    JsonDocument d;
    d["t"] = "hello";
    d["v"] = PROTOCOL_VERSION;
    d["id"] = model.id;
    d["fw"] = KEYPAD_FW_VERSION;
    d["name"] = model.name;
    d["paired"] = stored.paired;
    JsonObject w = d["wifi"].to<JsonObject>();
    w["state"] = wifiName(model.wifi);
    if (model.ssid[0]) w["ssid"] = model.ssid;
    if (model.wifi == WifiState::Up) {
        w["ip"] = model.ip;
        w["rssi"] = model.rssi;
    }
    if (model.battery >= 0) d["bat"] = model.battery;
    sendTo(src, d);
}

void sendOta(Src src, int off, bool haveOk, bool ok, const char *err) {
    JsonDocument d;
    d["t"] = "ota";
    d["off"] = off;
    if (haveOk) d["ok"] = ok;
    if (err) d["err"] = err;
    sendTo(src, d);
}

// ---- parsing helpers ----------------------------------------------------------------------

void copyText(char *dst, size_t n, const char *src) {
    strlcpy(dst, src ? src : "", n);
    textSanitize(dst);
}

int clampInt(int v, int lo, int hi);

Tone toneOf(const char *s) {
    if (!s) return Tone::Accent;
    if (!strcmp(s, "ok")) return Tone::Ok;
    if (!strcmp(s, "warn")) return Tone::Warn;
    if (!strcmp(s, "danger")) return Tone::Danger;
    if (!strcmp(s, "dim")) return Tone::Dim;
    if (!strcmp(s, "info")) return Tone::Info;
    return Tone::Accent;
}

// ---- host messages ---------------------------------------------------------------------------

void applySettings(JsonDocument &doc) {
    int b = doc["brightness"] | (int)stored.brightness;
    b = b < 5 ? 5 : b > 100 ? 100 : b;
    const char *name = doc["name"] | "";
    bool changed = b != stored.brightness || (name[0] && strcmp(name, stored.name) != 0);
    stored.brightness = (uint8_t)b;
    if (name[0]) strlcpy(stored.name, name, sizeof(stored.name));
    model.brightness = stored.brightness;
    copyText(model.name, sizeof(model.name), stored.name);
    if (doc["face"].is<int>()) {
        int f = doc["face"].as<int>();
        if (f >= 0 && f < faceCount() && f != stored.face) stored.face = (uint8_t)f, changed = true;
    }
    if (doc["sound"].is<bool>() && doc["sound"].as<bool>() != stored.sound) stored.sound = doc["sound"].as<bool>(), changed = true;
    if (doc["full"].is<bool>() && doc["full"].as<bool>() != stored.full) stored.full = doc["full"].as<bool>(), changed = true;
    model.full = stored.full;
    if (model.full) wake();
    model.face = stored.face;
    model.sound = stored.sound;
    soundMute(!model.sound);
    if (changed) storeSave(stored);
}


int clampInt(int v, int lo, int hi);

// Something now needs you that did not before: light the screen up.
bool needsYou(Phase p) { return p == Phase::Attention || p == Phase::Done || p == Phase::Error; }

void applyStatus(JsonDocument &doc) {
    StatusModel &st = model.status;
    char prevSel[sizeof(st.sel)];
    strlcpy(prevSel, st.sel, sizeof(prevSel));
    bool wasWaiting[MAX_SESSIONS] = {};
    char wasId[MAX_SESSIONS][9];
    char wasAsk[MAX_SESSIONS][9];
    uint32_t wasAskAt[MAX_SESSIONS];
    uint8_t wasN = st.n;
    for (uint8_t i = 0; i < wasN; i++) {
        wasWaiting[i] = needsYou(st.s[i].phase);
        strlcpy(wasId[i], st.s[i].id, sizeof(wasId[i]));
        strlcpy(wasAsk[i], st.s[i].ask, sizeof(wasAsk[i]));
        wasAskAt[i] = st.s[i].askAt;
    }
    st.n = 0;
    uint32_t now = millis();
    bool urgent = false;
    Chime chime = Chime::None;
    for (JsonObjectConst s : doc["sessions"].as<JsonArrayConst>()) {
        if (st.n >= MAX_SESSIONS) break;
        SessionInfo &x = st.s[st.n++];
        strlcpy(x.id, s["id"] | "", sizeof(x.id));
        x.slot = (int8_t)clampInt(s["slot"] | (int)(st.n - 1), 0, MAX_SESSIONS - 1);
        copyText(x.project, sizeof(x.project), s["project"] | "");
        copyText(x.name, sizeof(x.name), s["name"] | "");
        x.phase = uiPhase(s["state"] | "");
        copyText(x.title, sizeof(x.title), s["title"] | "");
        copyText(x.detail, sizeof(x.detail), s["detail"] | "");
        strlcpy(x.mode, s["mode"] | "", sizeof(x.mode));
        x.sub = (uint8_t)clampInt(s["sub"] | 0, 0, 99);
        x.bg = (uint8_t)clampInt(s["bg"] | 0, 0, 99);
        x.startedAt = now - (uint32_t)(s["since"] | 0) * 1000u;
        x.activeAt = now - (uint32_t)(s["ago"] | 0) * 1000u;
        strlcpy(x.ask, s["ask"] | "", sizeof(x.ask));
        x.askAt = now;
        for (uint8_t i = 0; i < wasN; i++)   // the same request as before keeps its arrival time
            if (x.ask[0] && !strcmp(wasId[i], x.id) && !strcmp(wasAsk[i], x.ask)) x.askAt = wasAskAt[i];
        if (needsYou(x.phase)) {
            bool before = false;
            for (uint8_t i = 0; i < wasN; i++) if (!strcmp(wasId[i], x.id)) before = wasWaiting[i];
            urgent |= !before;
            if (!before) {
                Chime c = x.phase == Phase::Attention ? Chime::Attention : x.phase == Phase::Error ? Chime::Error : Chime::Done;
                if (chime == Chime::None || c == Chime::Attention) chime = c;
            }
        }
    }
    strlcpy(st.sel, doc["sel"] | "", sizeof(st.sel));
    model.view = -1;
    for (uint8_t i = 0; i < st.n; i++) if (!strcmp(st.s[i].id, st.sel)) model.view = (int8_t)i;
    if (model.view < 0 && st.n) model.view = 0;
    if (strcmp(prevSel, st.sel) != 0) {   // another session: its transcript arrives as a new feed
        model.logScroll = 0;
        st.nLog = 0;
        st.logVer++;
        model.switchedAt = now;
    }
    if (chime != Chime::None) soundPlay(chime);
    if (urgent) wake();   // something needs you: full brightness, so it catches your eye
}

// ---- the transcript feed ----------------------------------------------------------------
// Each entry's text sits in one pool, NUL-terminated, oldest first.
size_t logUsed(const StatusModel &st) {
    return st.nLog ? st.log[st.nLog - 1].off + strlen(st.logText + st.log[st.nLog - 1].off) + 1 : 0;
}

void dropOldest(StatusModel &st, int n) {
    if (n <= 0) return;
    if (n >= st.nLog) { st.nLog = 0; return; }
    size_t used = logUsed(st), shift = st.log[n].off;
    memmove(st.logText, st.logText + shift, used - shift);
    for (int i = n; i < st.nLog; i++) {
        st.log[i - n] = st.log[i];
        st.log[i - n].off = (uint16_t)(st.log[i].off - shift);
    }
    st.nLog -= n;
}

void appendLog(StatusModel &st, JsonObjectConst l) {
    const char *t = l["t"] | "";
    while (st.nLog > 0 && (st.nLog >= MAX_LOG || logUsed(st) + strlen(t) + 2 >= LOG_POOL)) dropOldest(st, 1);
    size_t used = logUsed(st);
    if (used + 2 >= LOG_POOL) return;
    LogEntry &e = st.log[st.nLog];
    const char *k = l["k"] | "c";
    e.k = k[0];
    e.off = (uint16_t)used;
    copyText(st.logText + used, LOG_POOL - used, t);
    st.nLog++;
}

// {"t":"feed","sid":..,"full":[entries]} replaces the transcript.
void applyFeed(JsonDocument &doc) {
    StatusModel &st = model.status;
    if (!st.logText || strcmp(doc["sid"] | "", st.sel) != 0) return;   // not the session on screen
    st.nLog = 0;
    for (JsonObjectConst l : doc["full"].as<JsonArrayConst>()) appendLog(st, l);
    st.logVer++;
}

void applyWifiConfig() { strlcpy(model.ssid, stored.ssid, sizeof(model.ssid)); }

void provision(JsonDocument &doc, Src src) {
    JsonDocument r;
    r["t"] = "provisioned";
    const char *key = doc["key"] | "";
    const char *host = doc["host"] | "";
    const char *ssid = doc["ssid"] | "";
    uint8_t newKey[sizeof(HostKey::key)];
    bool ok = host[0] && strlen(host) < sizeof(HostKey::id) && ssid[0] && strlen(ssid) < sizeof(stored.ssid) &&
              hexDecode(key, newKey, sizeof(newKey));
    if (!ok) {
        r["ok"] = false;
        r["err"] = "invalid settings";
        sendTo(src, r);
        return;
    }
    if (!storeSetHost(stored, host, newKey)) {   // this computer is added next to the others
        r["ok"] = false;
        r["err"] = "paired with 3 other computers: forget one first";
        sendTo(src, r);
        return;
    }
    strlcpy(stored.ssid, ssid, sizeof(stored.ssid));
    strlcpy(stored.pass, doc["pass"] | "", sizeof(stored.pass));
    if (const char *n = doc["name"]; n && n[0]) strlcpy(stored.name, n, sizeof(stored.name));
    storeSave(stored);
    model.paired = true;
    copyText(model.name, sizeof(model.name), stored.name);
    r["ok"] = true;
    sendTo(src, r);
    applyWifiConfig();
    linkConfigure(stored);
    appToast("Paired. Joining Wi-Fi...", Tone::Ok, 3000);
}

// From the cable: forget every computer and the Wi-Fi. From a computer over Wi-Fi: forget that one only.
void unpair(bool fromHost) {
    char who[sizeof(HostKey::id)];
    strlcpy(who, fromHost ? linkHost() : "", sizeof(who));
    if (fromHost && !who[0]) return;   // no session to name: never mistaken for "forget everything"
    storeRemoveHost(stored, who);
    if (!stored.paired) stored.ssid[0] = stored.pass[0] = '\0';
    storeSave(stored);
    model.paired = stored.paired;
    host.greeted = false;
    applyWifiConfig();
    linkConfigure(stored);
    appToast("Wi-Fi pairing removed", Tone::Warn, 3000);
}

void onKey(const KeyEvent &ev);

// Where to go when an update ends or fails.
Mode afterOta() { return Mode::Home; }

void onMessage(char *json, size_t len, Src src) {
    JsonDocument doc;
    if (deserializeJson(doc, json, len)) return;
    const char *t = doc["t"] | "";
    if (!t[0]) return;
    bool net = src == Src::Net;
    if (net) model.lastHostAt = host.lastRx = millis();

    // The host's hello: it introduces itself, we introduce ourselves. Over USB that is all it does.
    if (!strcmp(t, "hello")) {
        if (net) {
            host.greeted = true;
            copyText(model.host, sizeof(model.host), doc["host"] | "");
            linkNamePeer(model.host);   // a second computer that finds the keypad busy is told who has it
            if (model.mode == Mode::Waiting || model.mode == Mode::Boot) model.mode = Mode::Home;
            markDirty();
        }
        sendHello(src);
        return;
    }
    if (!strcmp(t, "ping")) {
        if (net && !host.greeted) sendHello(src);
        JsonDocument p;
        p["t"] = "pong";
        p["bat"] = model.battery;   // -1 = unknown / on USB power
        p["wifi"] = wifiName(model.wifi);
        p["rssi"] = model.rssi;
        sendTo(src, p);
        return;
    }
    // Pairing needs the cable (physical access).
    if (!strcmp(t, "provision")) {
        if (!net) provision(doc, src);
        markDirty();
        return;
    }
    // Forgetting works over the cable or from the paired host over Wi-Fi.
    if (!strcmp(t, "unpair")) {
        if (!net || host.greeted) unpair(net);
        markDirty();
        return;
    }
    // Everything below is for the host on Wi-Fi, once it has said hello.
    if (!net) return;
    if (!host.greeted) {
        sendHello(src);
        return;
    }

    if (!strcmp(t, "settings")) {
        applySettings(doc);
    } else if (!strcmp(t, "status")) {
        applyStatus(doc);
    } else if (!strcmp(t, "feed")) {
        applyFeed(doc);
    } else if (!strcmp(t, "demo")) {   // preview every state on the home face
        uint32_t ms = doc["ms"] | 40000u;
        model.demoAt = millis();
        model.demoUntil = model.demoAt + (ms > 120000u ? 120000u : ms);
        model.mode = Mode::Home;
        model.card = false;
        wake();
    } else if (!strcmp(t, "toast")) {
        const char *lv = doc["level"] | "info";
        appToast(doc["text"] | "", !strcmp(lv, "info") ? Tone::Info : toneOf(lv), doc["ms"] | 2500);
    } else if (!strcmp(t, "ota_begin")) {
        const char *err = nullptr;
        bool ok = otaBegin(doc["size"] | 0, doc["md5"] | "", &err);
        model.mode = ok ? Mode::Ota : afterOta();
        model.otaPct = 0;
        sendOta(src, 0, !ok, ok, err);
    } else if (!strcmp(t, "ota_data")) {
        const char *err = nullptr;
        int off = doc["off"] | -1;
        bool ok = off >= 0 && otaWrite((size_t)off, doc["d"] | "", &err);
        model.otaPct = otaPercent();
        sendOta(src, off, !ok, ok, err);
        if (!ok) model.mode = afterOta();
    } else if (!strcmp(t, "ota_end")) {
        const char *err = nullptr;
        bool ok = otaFinish(&err);
        sendOta(src, 0, true, ok, err);
        if (ok) {
            Serial.flush();
            delay(300);
            ESP.restart();
        }
        model.mode = afterOta();
    }
    markDirty();
}

// ---- keys ----------------------------------------------------------------------------------

int clampInt(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

void sendSid(const char *t, const char *sid) {
    JsonDocument d;
    d["t"] = t;
    d["sid"] = sid;
    sendHost(d);
}

// A quick action for the host to carry out (brightness, the finished alert).
void sendAct(const char *name) {
    JsonDocument d;
    d["t"] = "act";
    d["a"] = name;
    sendHost(d);
}

SessionInfo *shownMut() {
    StatusModel &st = model.status;
    return model.view >= 0 && model.view < st.n ? &st.s[model.view] : nullptr;
}

const SessionInfo *shown() {
    const StatusModel &st = model.status;
    return model.view >= 0 && model.view < st.n ? &st.s[model.view] : nullptr;
}

const char *label(const SessionInfo &x) { return x.project[0] ? x.project : x.name[0] ? x.name : x.id; }

void note(const char *fmt, const char *what) {
    snprintf(model.sent, sizeof(model.sent), fmt, what);
    model.sentUntil = millis() + SENT_MS;
}

// Shows session i (index into status.s) at once; the host follows and sends its transcript.
void show(int i) {
    StatusModel &st = model.status;
    if (i < 0 || i >= st.n) return;
    if (i != model.view) {
        model.view = (int8_t)i;
        strlcpy(st.sel, st.s[i].id, sizeof(st.sel));
        st.nLog = 0;   // that transcript belonged to the previous session; the host sends the new one
        st.logVer++;
        model.logScroll = 0;
        model.switchedAt = millis();
    }
    sendSid("session", st.s[i].id);   // also when it is the one shown: hold it there
}

void bringToFront() {
    if (const SessionInfo *x = shown()) {
        sendSid("focus", x->id);
        note("Switching to %s", label(*x));
    }
}

// The session on key `slot` (0-7), or -1.
int bySlot(int slot) {
    for (uint8_t i = 0; i < model.status.n; i++) if (model.status.s[i].slot == slot) return i;
    return -1;
}

// The knob walks the sessions in key order.
void step(int d) {
    const StatusModel &st = model.status;
    if (!st.n) return;
    int cur = shown() ? shown()->slot : -1;
    for (int k = 1; k <= MAX_SESSIONS; k++) {
        int slot = ((cur < 0 ? (d > 0 ? -1 : 0) : cur) + d * k + 2 * MAX_SESSIONS) % MAX_SESSIONS;
        int i = bySlot(slot);
        if (i >= 0) {
            show(i);
            return;
        }
    }
}

// The shown session's permission request, answered: 7 yes, 5 no. True if the key was taken.
bool askKey(uint8_t key) {
    SessionInfo *x = shownMut();
    if (!x || !x->ask[0] || x->phase != Phase::Attention || (key != KEY_ENTER && key != KEY_ESC)) return false;
    uint32_t now = millis();
    if (now - x->askAt < ASK_GUARD_MS || now - model.switchedAt < ASK_GUARD_MS) return true;   // too soon: not a decision
    bool yes = key == KEY_ENTER;
    JsonDocument d;
    d["t"] = "answer";
    d["sid"] = x->id;
    d["ask"] = x->ask;
    d["yes"] = yes;
    sendHost(d);
    x->ask[0] = '\0';   // answered: the host's next status says what happened
    note(yes ? "Allowed: %s" : "Denied: %s", label(*x));
    soundPlay(Chime::Click);
    return true;
}

void homeKey(uint8_t key) {
    if (askKey(key)) return;
    if (key == KEY_UP || key == KEY_DOWN) {
        step(key == KEY_UP ? -1 : 1);
    } else if (key >= 1 && key <= 8) {
        int i = bySlot(key - 1);
        if (i < 0) return;
        if (i == model.view) bringToFront();   // the same key again: go to its terminal
        else show(i);
    }
}

void detailKey(uint8_t key) {
    if (key == KEY_UP || key == KEY_DOWN) {
        model.logScroll = (int16_t)clampInt(model.logScroll + (key == KEY_UP ? 1 : -1), 0, model.logMax);
    } else if (key == KEY_ESC) {
        if (model.logScroll) model.logScroll = 0;   // back to the newest line, then home
        else model.mode = Mode::Home, model.card = false;
    } else if (key == KEY_ENTER) {
        bringToFront();
    } else if (key == KEY_BRIGHT) {
        sendAct("bright");
    } else if (key == KEY_ALERT) {
        sendAct("alert");
    }
}

void onKey(const KeyEvent &ev) {
    if (!ev.clean) return;   // one key at a time (the matrix has no diodes)
    if (model.demoUntil && (int32_t)(millis() - model.demoUntil) < 0) {   // a key ends the preview, and only that
        if (ev.action == KeyAction::Release) model.demoUntil = 0;
        return;
    }
    if (ev.key == KEY_ENC) {   // the knob: a press brings to front, a hold opens the transcript
        if (ev.action != KeyAction::Release) return;
        if (wakeOnly()) return;
        bool hold = ev.at - ev.pressedAt >= LONG_PRESS_MS;
        if (model.mode == Mode::Home && hold && !model.card) {
            model.card = true;   // icon -> card
        } else if (model.mode == Mode::Home && hold) {
            if (shown()) {   // card -> transcript
                model.logScroll = 0;
                model.mode = Mode::Detail;
            } else {
                model.card = false;
            }
        } else if (model.mode == Mode::Detail && hold) {
            model.mode = Mode::Home;   // transcript -> icon
            model.card = false;
        } else if (model.mode == Mode::Home || model.mode == Mode::Detail) {
            bringToFront();
        }
        return;
    }
    if (ev.action != KeyAction::Press) return;
    if (wakeOnly()) return;   // the first press on a dim screen only wakes it
    if (model.mode == Mode::Home) homeKey(ev.key);
    else if (model.mode == Mode::Detail) detailKey(ev.key);
}

// The knob switches sessions one per detent; in the transcript it scrolls, faster when turned fast.
void onEncoder(int32_t steps) {
    if (wakeOnly()) return;
    static uint32_t lastTurn = 0;
    uint32_t now = millis();
    uint32_t gap = now - lastTurn;
    lastTurn = now;
    int32_t n = steps < 0 ? -steps : steps;
    uint8_t key = steps < 0 ? KEY_UP : KEY_DOWN;
    if (model.mode == Mode::Detail) {
        int32_t total = n * (gap < KNOB_FAST_MS ? 4 : gap < KNOB_QUICK_MS ? 2 : 1);
        for (int32_t i = 0; i < total; i++) detailKey(key);
    } else if (model.mode == Mode::Home) {
        for (int32_t i = 0; i < n; i++) homeKey(key);
    }
}

// ---- periodic ----------------------------------------------------------------------------

void tick() {
    uint32_t now = millis();
    // Host liveness: the host pings every couple of seconds.
    if (host.greeted && (now - host.lastRx > HOST_TIMEOUT_MS || !linkNetAuthed())) {
        host.greeted = false;
        markDirty();
    }
    model.wifiHost = host.greeted;
    bool connected = host.greeted;

    if (model.mode == Mode::Boot && now - bootAt > 1200) model.mode = connected ? Mode::Home : Mode::Waiting;
    if (!connected && (model.mode == Mode::Home || model.mode == Mode::Detail || model.mode == Mode::Ota)) {
        model.mode = Mode::Waiting;   // includes an update whose host went away
        otaAbort();
    }
    if (model.mode == Mode::Ota && !otaRunning()) model.mode = connected ? afterOta() : Mode::Waiting;
    if (model.mode == Mode::Detail && !shown()) model.mode = Mode::Home;

    // Idle on battery: dim the backlight (never during an update, and never when running from a
    // wire). A key press or something needing you lights it up again.
    bool canDim = model.mode == Mode::Home || model.mode == Mode::Detail || model.mode == Mode::Waiting;
    bool dim = canDim && !model.full && !model.usbPower && now - model.lastActivity > DIM_AFTER_MS;
    if (dim != model.dimmed) {
        model.dimmed = dim;
        markDirty();
    }

    WifiStatus w = linkWifi();
    if (w.state != model.wifi || strcmp(w.ip, model.ip) != 0) {
        model.wifi = w.state;
        strlcpy(model.ip, w.ip, sizeof(model.ip));
        markDirty();
    }
    model.rssi = w.rssi;
    if (now - lastBattery > 10000 || lastBattery == 0) {
        lastBattery = now;
        model.battery = batteryPercent();
        model.usbPower = usbPowered();
    }
}

}  // namespace

void appToast(const char *text, Tone tone, uint32_t ms) {
    wake();
    copyText(model.toast, sizeof(model.toast), text);
    model.toastTone = tone;
    model.toastUntil = millis() + ms;
    markDirty();
}

void appBegin() {
    bootAt = millis();
    storeLoad(stored);
    uint64_t mac = ESP.getEfuseMac();   // bytes in little-endian order
    snprintf(model.id, sizeof(model.id), "kp-%02x%02x%02x", (uint8_t)(mac >> 24), (uint8_t)(mac >> 32),
             (uint8_t)(mac >> 40));
    if (!stored.name[0]) strlcpy(stored.name, model.id, sizeof(stored.name));
    model.mode = Mode::Boot;
    model.brightness = stored.brightness;
    model.face = stored.face < faceCount() ? stored.face : 0;
    model.sound = stored.sound;
    model.full = stored.full;
    soundMute(!model.sound);
    model.paired = stored.paired;
    model.battery = -1;
    model.usbPower = usbPowered();
    model.status.logText = (char *)bigAlloc(LOG_POOL);
    copyText(model.name, sizeof(model.name), stored.name);
    applyWifiConfig();
    linkBegin(onMessage, model.id);
    linkConfigure(stored);
}

bool appLoop() {
    linkPoll();
    inputPoll();
    KeyEvent ev;
    while (inputNext(ev)) {
        onKey(ev);
        markDirty();
    }
    if (int32_t steps = inputTakeSteps()) {
        onEncoder(steps);
        markDirty();
    }
    tick();
    bool d = dirty;
    dirty = false;
    return d;
}
