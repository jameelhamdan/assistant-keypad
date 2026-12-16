# Plan: Keypad as a session monitor and tab switcher

Same hardware (T-Display S3, 320x170, 8 keys in 2x4, knob), same transport (pairing, AES-GCM Wi-Fi, mDNS, OTA, updater, tray). What changes is what the host tracks and what the screen shows.

**New purpose:** see what every Claude Code session is doing at a glance, see which one needs you, and press a key to bring its terminal tab to the front.

Assumptions (correct me if wrong): "sward" = **swarm** (several subagents running at once), "sheet" = **shape** (each state gets its own icon shape as well as a color, so it reads without relying on color).

---

## 1. State model (host `core/sessions.py`)
Replace the five `PHASES` with activity states, derived from hooks + transcript:

| State | Meaning | Source | Icon (color / animation) |
|---|---|---|---|
| `idle` | open, nothing running | SessionStart, Stop after seen | gray spark, static, slow breathe |
| `thinking` | turn started, no tool yet / assistant text streaming | UserPromptSubmit, transcript assistant text | orange spark, rotating |
| `tool` | running a tool (`detail` = `Bash(pytest)`) | PreToolUse / PostToolUse (all tools) | orange spark rotating + small tool glyph |
| `agent` | 1 subagent running | SubagentStart / SubagentStop (or Task tool_use / result) | blue spark + 1 orbiting dot |
| `swarm` | 2+ subagents in parallel | same, count > 1 | purple spark + N orbiting dots (max 6) |
| `background` | turn ended but a background shell/task is still running | Bash `run_in_background`, BashOutput/KillShell, task-notification lines | teal spark, slow pulse ring |
| `attention` | needs you: permission prompt, AskUserQuestion, Notification hook | PermissionRequest, PreToolUse(AskUserQuestion), Notification | amber/red, blinking, `!` shape |
| `done` | finished and **you haven't looked yet** | Stop | green spark + check, gentle pulse |
| `error` | API error / interrupted / failed stop | StopFailure, transcript error/interrupt | red, static `x` shape |
| `ended` | internal; dropped from list | SessionEnd | — |

Plus per session: `subagents` (count), `bg` (count of background jobs), `since` (turn timer), `unseen` (bool), `tool`, `name` (tab title), `project`, `window` (focus handle, host-only).

`done` → `idle` when: you press its key, the host sees its terminal window/tab become foreground, or you submit a new prompt there.

This replaces the CLAUDE.md rule "five words in PHASES"; the new list becomes the rule and `ui.cpp` must use only those words.

## 2. Hooks (`claudecfg.py`, `hook.py`, `core/hooks.py`)

- Register **all non-blocking**: SessionStart, SessionEnd, UserPromptSubmit, PreToolUse (no matcher), PostToolUse, SubagentStart, SubagentStop, Notification, Stop, PreCompact. Every hook answers `{}` instantly (QUICK_TIMEOUT). No blocking hooks → Claude Code never waits on the keypad.
- `hook.py` (stdlib only, as now) additionally sends, on SessionStart only, a **terminal locator**: parent PID chain, and on macOS the TTY (`os.ttyname` of stdin/stderr or `ps -o tty= -p <ppid>`), on Windows the console/process ancestry (via `ctypes`, stdlib). Env hints: `TERM_PROGRAM`, `WT_SESSION`, `ITERM_SESSION_ID`, `VSCODE_PID`, `TMUX`. All of this stays local.
- Drop permission/question/continue decision code (`core/hooks.py` permission/stop/ask paths, `core/dialogs.py`, `screen`/`press` templates). See decision D1.
- Remove `CLAUDE_CODE_STOP_HOOK_BLOCK_CAP` handling from the installer (only needed for continue).

## 3. Tab switching (new `host/keypad/focus/`)

One module per platform behind `focus.locate(locator) -> Handle` and `focus.activate(handle) -> bool`, plus `focus.foreground() -> Handle` (to clear `unseen`).

**Windows**
- conhost / any windowed terminal: walk ancestry to the process owning a top-level window (`EnumWindows` + `GetWindowThreadProcessId`), `SetForegroundWindow` (with the `AllowSetForegroundWindow` / `AttachThreadInput` workaround, since the tray is not foreground).
- Windows Terminal: one window holds many tabs, all same PID. Select tab by **UI Automation** (TabItem whose name equals the session's tab title, which Claude Code sets; we already read that title from the transcript). Fallback: `WT_SESSION` GUID recorded at start; fallback 2: focus the window only.
- VS Code / Cursor integrated terminal: focus the window (`VSCODE_PID` ancestry). Tab-level selection not reliable; window only in v1.

**macOS**
- Terminal.app and iTerm2: AppleScript "select the tab whose tty is X" (both expose tty per tab/session). `osascript` via `osutil.run`. Needs Automation permission once (prompted by macOS).
- Others (Ghostty, WezTerm, Kitty, VS Code): activate the app by PID (`NSRunningApplication` via `osascript`/`open -a`); WezTerm/Kitty have CLIs (`wezterm cli activate-pane`, `kitty @ focus-window`) as later add-ons.
- tmux: `tmux select-window -t <pane>` then activate the terminal.

Foreground detection (for auto-clearing `done`): Windows `GetForegroundWindow` + UIA selected tab; macOS frontmost app + AppleScript selected tab tty. Polled every 1 s in the agent loop.

## 4. Protocol (`proto.py`, `proto/PROTOCOL.md`, `config.h`)

State words change meaning → **bump `PROTOCOL_VERSION` 4 → 5** and `proto.VERSION`.

- `status.sessions[]` gains `sub` (subagent count), `bg` (background count), `unseen` (0/1), `tool` (short tool name), `slot` (stable 0–7 key slot). `state` uses the new words.
- New host→device `focus_result` (`{"t":"toast"...}` is enough: "Switched to api" / "Can't find the window for api").
- New device→host `{"t":"focus","sid":"abc12345"}` (switch to that tab), `{"t":"seen","sid":...}` (mark read without switching).
- Removed: `screen`, `close`, `press`, `tune`, the `prompt`/`select`/`multi` templates. `feed` stays (detail view).
- `act`: keep `bright`, `alert`; replace `pause`/`ask` with `mute` (no attention flash/buzz).

**Stable slots:** a session keeps its key 1–8 for its lifetime (lowest free slot on start), so muscle memory works. More than 8 sessions: the oldest idle one loses its slot.

## 5. Firmware (`app.cpp`, `ui.cpp`, `model.h`)

New main screen **Session**: one session per screen (replaces Status as home).

```
+------------------------------------------------------------+
| ● ● ◐ ! ○ · · ·                    api · Fix tests   ▮ wifi |  slot strip: one mini icon per slot 1-8
|                                                            |
|      [ big animated Claude spark ]   Working                |
|                                      Bash(pytest)          |
|                                      3 agents · 1m12s      |
|                                                            |
| last line of Claude's text / tool                          |
+------------------------------------------------------------+
```

- **Shown session:** the one with the latest activity. On activity elsewhere the screen switches to that session and highlights it (brief flash/slide + its slot icon pulses). `attention` always wins over plain activity.
- **Manual pin:** knob turn steps through sessions; the chosen one stays shown until a session needs you (`attention`/`done`) or after N s of no input (D5). Same "chosen" rule as today's `Sessions._chosen`.
- **Slot strip** (top): 8 mini icons in key order, color + shape per state, so other sessions' state is still visible. Key N shows that session (D6: show vs. focus).
- **Big icon:** procedural Claude spark ~64 px (extends `gStar`): rotate (working/tool), orbiting dots (agent/swarm, N dots), pulse ring (background), blink `!` (attention), check + pulse (done), static gray (idle), `x` (error).
- **Keys:** knob turn = previous/next session; knob press / key 7 = focus its terminal tab; key 6 = transcript detail (existing `drawTranscript`, knob scrolls, key 5 back); key 5 = mark seen; keys 1-4, 8 = jump to slot (D6).
- Animation: ~30 fps redraw of the icon rect and strip only (partial canvas push); full redraw on status change. Check frame time on hardware.
- Remove: dialog/prompt/multi screens, Tune, press-safety code for decisions, session picker list. Keep: Waiting, Boot, OTA, toasts, dimming, brightness.

## 6. Host agent / tray

- `core/agent.py`: drop dialogs/tune; add slot allocation, subagent/background counters, `unseen`, foreground polling, `focus` handler that calls `focus.activate` and toasts the result.
- `core/transcript.py`: also read sidechain lines just to count running subagents (Task tool_use without result), background shells, task-notification lines, and to switch `thinking`/`tool` state. Still never forwards tool output.
- `core/tune.py`, `core/dialogs.py`, decision parts of `core/hooks.py` and `core/text.py` permission helpers: delete (D1).
- `config.py`: remove `timeout`, `ask_when_finished`, `always_for_session`; add `notify_on` (attention/done), `focus.enabled`, `grid|list`.
- Tray: menu shows the same per-session states; tray icon color = worst state (attention > done > working > idle). Optional: same "switch to" items in the tray menu (free, reuses focus module).

## 7. Tests, sim, docs

- Host: rewrite `test_hooks`, `test_agent`, `test_sessions`, `test_states` for new states; new `test_focus_win.py` / `test_focus_mac.py` with the OS calls faked; drop `test_dialogs`, `test_tune`, dialog e2e cases; `fakekeypad.py` gains `focus`/`seen`.
- Sim: new scenarios (grid with every state, swarm, attention blink, detail view), regenerate `docs/img/screens.png` via `shots.py`.
- Docs: PRODUCT.md (new goals: glance + switch; non-goals: approvals), FEATURES.md, ARCHITECTURE.md, PROTOCOL.md v5, README, CLAUDE.md rules (new state list, "nothing auto-approved" rule becomes moot → replace with "the keypad never sends input to Claude Code").

## 8. Phases

| # | Deliverable | Verifies |
|---|---|---|
| 1 | Host state model + all hooks non-blocking + slots + protocol v5 fields; firmware session screen + slot strip with static icons, auto-switch on activity; key → toast "would focus" | sim e2e, host tests |
| 2 | Focus: Windows (conhost, Windows Terminal UIA, VS Code window) + macOS (Terminal, iTerm2); foreground → clears `unseen` | manual on both OSes, faked unit tests |
| 3 | Animated icons per state, attention blink, partial redraw, Detail view | sim shots, frame time on HW |
| 4 | Remove decisions/tune/dialogs code, config + installer cleanup, docs | `make test lint`, installer round trip |
| 5 | Extras: tmux/WezTerm/Kitty focus, tray "switch to", list layout | — |

## Status (2026-12-16)

Done: phases 1, 3 and 4 on Windows. The tag `approvals-last` marks the last commit with approvals. Host state model, slots, protocol v5, hooks that never wait, Windows focus (window + Windows Terminal tab by UI Automation), macOS focus (written, untested), firmware home/transcript screens with animated state icons, sim scenarios/tests, PROTOCOL.md, CLAUDE.md. Flashed to the keypad, which runs on Wi-Fi with the new host.

Open: README, PRODUCT.md, FEATURES.md, ARCHITECTURE.md, HARDWARE.md key diagram; `docs/img/screens.png`; macOS focus on real hardware; sessions started before Keypad have no locator (switching needs a restart of that session); VS Code tabs (window only).

## 9. Decisions (taken: the recommendations)

- **D1. Keep approvals?** Recommendation: remove (hooks become instant, much less code, matches new purpose). Alternative: keep behind a setting off by default (keeps ~1000 lines + protocol surface alive).
- **D2. Which terminals must work in v1?** Recommendation: Windows Terminal, VS Code, macOS Terminal + iTerm2.
- **D3. More than 8 sessions:** evict oldest idle from the slot strip (recommended); the knob can still reach all.
- **D4. Confirm** "sward" = swarm and "sheet" = shape.
- **D5. Auto-switch vs. reading:** if you are reading one session, should activity elsewhere yank the screen? Recommendation: auto-switch only on `attention`/`done`, or after 10 s without keypad input; plain tool activity only pulses its slot icon. Otherwise a busy swarm makes the screen flicker between sessions.
- **D6. Number keys:** key N shows that session on the keypad (recommended; knob press then focuses the tab), or key N focuses its tab directly (one press, but no preview).
- **D7. Should showing a session on the keypad mark it seen?** Recommendation: no; only focusing the tab, key 5, or a new prompt clears `done`.
- **D8. Does focusing a tab require the keypad press, or also auto-focus the PC on attention?** Recommendation: never move PC focus without a press (stealing focus while typing is worse than missing a prompt).

## Conflicts with current rules / code

- CLAUDE.md "Session states are the five words in PHASES" → replaced by the new state list.
- CLAUDE.md "Nothing is ever auto-approved; on timeout or pause falls back to the terminal" → moot if D1 removes approvals; replace with "the keypad never sends input to Claude Code".
- PRODUCT.md goals 1-3 and non-goal "not a general UI" are about decisions → rewrite.
- Protocol v4 → v5: every paired keypad must be reflashed over USB once (old firmware is rejected by `bad_hello`); OTA can't bridge it because the old host/firmware pair stop talking. Ship host + firmware together and say so in the release.
- `config.json` keys `timeout`, `ask_when_finished`, `always_for_session` disappear: load must ignore them (it already ignores unknown keys? verify in `config.py`).
- Installer: existing users have blocking hooks and `CLAUDE_CODE_STOP_HOOK_BLOCK_CAP` in `~/.claude/settings.json`; `claudecfg` must migrate (remove old entries, add new) or `installed()` reports stale.
- Hook volume: PreToolUse/PostToolUse on every tool call spawns the hook process twice per tool (~50–150 ms Python start each, more on Windows). Consider only PostToolUse, or derive tool state from the transcript (already polled every 0.3 s) and keep hooks for Notification/Subagent*/Stop only.
- `dimmed` logic assumes requests wake the screen; must become "attention/done wakes it".

## Risks

- Windows Terminal has no public tab API; UIA by tab title breaks if two tabs share a title (fallback: window only). Foreground switching from a background process is restricted on Windows; needs the AttachThreadInput workaround and may flash the taskbar instead.
- Subagent/background counts depend on hook events and transcript format; Claude Code changes can break them (degrade to `tool`/`thinking`).
- macOS Automation permission prompt on first switch.
- Animation cost on the ESP32 canvas; mitigated by partial redraw.
