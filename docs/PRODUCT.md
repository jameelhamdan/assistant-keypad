# Keypad: product document

## Summary

Keypad is a hardware companion for [Claude Code](https://claude.com/claude-code). A small ESP32 device (color screen, 8 keys, a knob) shows what each of your Claude Code sessions is doing with an animated Claude icon, brings the session that needs you to the front, and with one key brings that session's terminal tab up on the PC. It talks to the PC over encrypted Wi-Fi. Windows 10/11 and macOS 12+.

Independent project, MIT licensed, not affiliated with Anthropic.

## Problem

People run several Claude Code sessions in several tabs and windows. Each works for a while and then stops: it finished, it needs a permission, it asks a question. Finding out which one, and then finding its tab, costs attention, and sessions sit idle while nobody notices.

## Product goals

1. See every session's state at a glance, from across the desk: working, agents, background work, needs you, finished.
2. The session that needs you comes to the front by itself.
3. One key brings that session's terminal tab to the front on the PC.
4. Stay out of Claude Code's way: the keypad decides nothing and never makes Claude Code wait.
5. Trustworthy on the network: paired, authenticated and encrypted, no web server, no cloud.

### Non-goals

- Answering prompts on the keypad (removed; tag `approvals-last` has it).
- A remote terminal; typing into Claude Code.
- Changing PC focus without a key press.

## Core experience

**Full-screen icon.** The shown session's Claude icon fills the screen, its color, shape and motion saying what it does. Dots along the top show the others.

**Details and transcript.** Hold the knob for a details card (title, project, mode, what it is doing, for how long), hold again for the transcript.

**Switching.** Keys 1-8 are the sessions' keys; a key shows its session, the same key again brings its terminal tab to the front. The knob turns through the sessions and its press brings the shown one to the front.

## Principles and guarantees

- **Nothing is decided.** Hooks only report and answer at once.
- **Focus moves only on a key press.**
- **Privacy.** Tool output and file contents are not read into the feed; secrets in prompts are redacted.
- **Security.** Pairing key per keypad, AES-256-GCM frames with HKDF-derived keys. A keypad pairs with up to three PCs and serves one at a time; one PC can use several keypads and the first answer wins.
- **Small footprint.** The hook command is stdlib-only; hooks are added and removed cleanly in `~/.claude/settings.json` (backed up first). Only outgoing HTTPS to GitHub for updates.

## Setup flow

1. Install Keypad (Windows setup.exe, no admin; macOS DMG).
2. Tray -> **Connect** to install the Claude Code hooks; restart open sessions.
3. Flash the keypad once over USB (`make flash`).
4. Plug in, tray -> **Add keypad...** (name, 2.4 GHz Wi-Fi network, password), or `keypad setup` from the command line. Unplug when it says it is connected over Wi-Fi.

Afterwards: firmware updates go over Wi-Fi from the tray; the client updates itself from GitHub releases, verifying the published SHA-256.

## Configuration

| Setting | Default | Purpose |
|---|---|---|
| `behavior.notify_when_finished` | true | Light up the keypad when Claude finishes |
| `behavior.auto_update` | true | Self-update from GitHub releases |

## Platform support and maturity

| Area | Status |
|---|---|
| Windows host, installer, auto-update, firmware OTA | Used on real hardware |
| Wi-Fi link, pairing, reconnect, decisions, questions | Used on real hardware |
| macOS app, DMG, auto-update, uninstall | Written and built in CI; untested on a Mac |
| Model/effort sliders, multi-PC handover, session-only "don't ask again" | Automated tests and simulator only |

Per-feature detail: [FEATURES.md](FEATURES.md).

## Quality and delivery

- Host tests (pytest), native firmware tests, and a PC simulator that compiles the real `app.cpp` and `ui.cpp`.
- Whole-product tests where the real host drives the simulated keypad.
- CI builds firmware and both installers and publishes a GitHub release per version tag; the version lives only in the git tag.

## Known gaps and open items

- macOS is unverified on real hardware.
- Exact hardware parts and 3D print settings are not recorded in the repository.
- Knob acceleration feel is untested on hardware.
- Wi-Fi is 2.4 GHz only.

## Related documents

[README](../README.md) · [FEATURES](FEATURES.md) · [HARDWARE](HARDWARE.md) · [ARCHITECTURE](ARCHITECTURE.md) · [DEVELOPMENT](DEVELOPMENT.md) · [PROTOCOL](../proto/PROTOCOL.md)
