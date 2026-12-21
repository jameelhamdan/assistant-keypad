# Keypad features

Everything Keypad does today. **Status** says how far each feature has been checked: **HW** = used on a real keypad, **Sim** = tested against the PC simulator with the real host, **Test** = automated host test only, **Untested** = written but never run end to end.

## 1. The keypad (ESP32, 320×170 screen, 8 keys, knob)

| Feature | What it does | Status |
|---|---|---|
| Full-screen state icon | The shown session's Claude icon fills the screen, animated by state: idle (grey, breathing), thinking (orange, turning), tool (dots circling), agent (one orbiting spark), swarm (one spark per subagent), background (spreading ring), needs you (amber, blinking, "!"), finished (green, tick), error (red, "x"). Dots along the top show the other sessions; one line names the shown one | Sim, HW (flashed) |
| Details card | Knob hold: the icon with title, project, permission mode, what it is doing, elapsed time, and a strip of every session on its key | Sim |
| Transcript | Knob hold again: your prompts, Claude's text (Markdown), tool calls, errors; the knob scrolls | Sim |
| Session keys | 1-8: show the session on that key; the same key again brings its terminal to the front. Keys stay with a session while it lives | Sim, Test |
| Knob | Turn: previous / next session (transcript: scroll, faster when turned fast). Press: bring the shown session's terminal to the front | Sim |
| Comes to the front | A session that starts needing you (request, finished, error) is shown and flashed in; plain activity switches at most every 4 s, and not within 10 s of a choice on the keypad | Test, Sim |
| Dimming | Dims on battery when idle; the next key only wakes it; something newly needing you wakes it | Sim |
| "Waiting for your computer" screen | Wi-Fi state, how long ago the PC was last seen | Sim |

## 2. Claude Code integration

| Feature | What it does | Status |
|---|---|---|
| Hooks; permission yes / no on the keypad | SessionStart/End, UserPromptSubmit, PreToolUse (AskUserQuestion only), Notification, Stop, StopFailure report and answer `{}` at once; PermissionRequest waits for 7 allow / 5 deny on the keypad, else `{}` (the terminal asks) | Test, HW (installed) |
| Tools, subagents, background jobs | Read from the session's transcript: the running tool, open Task/Agent calls, `run_in_background` jobs until their notification | Test |
| Finished until seen | A finished turn stays marked until its terminal tab is in front on the PC; finishing in the tab you look at is never flagged | Test |
| Transcript privacy | Tool output and file contents are not read into the feed; secrets in prompts are redacted | Test |
| Hooks installer | Adds/removes only its own hooks in `~/.claude/settings.json` (backup first); removes the Stop-hook cap older versions set | Test, HW |

## 3. Tab switching

| Feature | What it does | Status |
|---|---|---|
| Locator | The SessionStart hook records the session's parent processes, tty and terminal environment; sessions started earlier are found by their Claude Code process's folder (psutil) | Test, HW (found on Windows) |
| Windows | The terminal's window comes to the front; in Windows Terminal the tab whose title is the session's is selected (UI Automation); VS Code / Zed: the window | Untested on HW |
| macOS | Terminal.app and iTerm2 select the tab by tty; tmux switches pane; other terminals come to the front as an app | Untested |
| Tray menu | Clicking a session brings its terminal to the front | Untested |

## 4. Connectivity and security

| Feature | What it does | Status |
|---|---|---|
| Wi-Fi link | The PC connects to the keypad (mDNS, last IP as fallback); AES-256-GCM frames with HKDF keys from the pairing key and both nonces | HW, Test (real socket rig) |
| USB | Setup only: pairing, unpairing, flashing | HW |
| Pairing | Tray → Add keypad…: three native pop-ups (name, Wi-Fi network, password); key stored in the keypad's NVS and the PC's state file | HW (Windows) |
| Up to 3 computers per keypad | One is served at a time; a second is told who has it (`busy`); tray → Use keypad here takes it over | Test (real socket rig) |
| Reconnect | A dropped link comes back by itself; the sessions are sent again | HW, Test |
| Health counters | `keypad status` shows reconnects, tab switches, hook timings | HW |
| Protocol versioning | Fields can be added without a version bump; mismatches show "flash the keypad" | Test |
| No web components | No HTTP server, page or browser anywhere; only outgoing HTTPS to GitHub for updates | By design |

## 5. The tray app (Windows notification area, macOS menu bar)

| Feature | What it does | Status |
|---|---|---|
| Status icon and tooltip | Colour shows what needs you; shows the shown session and keypad count | HW |
| Keypads menu | Rename, Set up / change Wi-Fi, Update firmware (over Wi-Fi, with progress), Use keypad here, Forget | Test, HW (firmware via cable) |
| Sessions menu | Pick the session the keypad shows | Test |
| Pause keypad | Decisions stay on the PC | Test |
| Options | Ask when finished (Always / Only when away / Never), light up on finish, session-only "don't ask again", update automatically | Test |
| Advanced | Edit settings file, open logs folder, check for updates, version | Test |
| Claude Code integration and Start at login | Toggles; login item is a Task Scheduler task (Windows) or LaunchAgent (macOS), restarted on crash | HW (Windows), Test |
| Uninstall (macOS) | Removes hooks and login item, then quits | Untested |

## 6. Install, update, uninstall

| Feature | What it does | Status |
|---|---|---|
| Windows installer | Per-user, no admin; installs hooks and the login task; stops the old copy first; upgrades in place | HW (Windows: 3.0.0 → 3.1.1, silent) |
| macOS app and DMG | Keypad.app in a disk image (ad-hoc signed unless a signing identity is set) | Untested (no Mac) |
| Uninstall | Windows: Apps & features removes hooks, login task and files; settings and pairing keys are kept (asked about only in an interactive uninstall); macOS: tray Uninstall | HW (Windows, silent); macOS untested |
| Auto-update of the PC/macOS client | Checks GitHub releases at start and every 6 h; verifies the SHA-256 GitHub publishes; installs silently when nothing is waiting on the keypad; manual check and opt-out in the tray | HW (Windows: 3.0.5 → 3.1.0 on its own in 33 s); macOS untested |
| Firmware update | Over Wi-Fi from the tray (MD5-checked chunks; the update only counts as done if the keypad returns with the new version) | HW (3.1.0-dev → 3.1.1 over Wi-Fi) |
| Config | `config.json`, reloaded when edited; unknown old keys are ignored | Test |

## 7. Development tooling

| Feature | What it does |
|---|---|
| PC simulator | The real `app.cpp` and `ui.cpp` on the PC: tests, screenshots, a live viewer |
| Whole-product tests | The real host (hooks, dialogs, hub) drives the simulated keypad and gets key presses back as decisions |
| Wi-Fi test rig | A fake keypad over a real encrypted TCP socket with the firmware's handshake rules |
| CI | Host tests, firmware build, simulator tests, Windows and macOS installers, a GitHub release per version tag |
| Screenshot gallery | `firmware/sim/shots.py` renders every screen; `demo.py` records it animated for the README |
