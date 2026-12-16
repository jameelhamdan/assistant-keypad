# Architecture

```mermaid
flowchart LR
    CC["Claude Code sessions"] -- "hooks: session start/end, prompt, permission request, question, notification, stop (report only)" --> A
    CC -. "transcript files (live feed)" .-> A
    A["keypad (tray + agent, one process)"] -- "Wi-Fi: TCP, AES-GCM; mDNS" --> K["keypad(s)"]
```

## Host (`host/keypad`)

One program, `keypad`. The tray hosts the agent; `keypad agent` runs it alone; `keypad hook <event>` is what Claude Code calls.

| Module | Role |
|---|---|
| `hook.py` | the hook command: standard library only (it starts on every prompt and decision), forwards a slimmed payload to the agent, prints `{}` on any failure |
| `ipc.py`, `server.py` | agent API on `127.0.0.1`, random port, token in `agent.json`; length-prefixed JSON; routes in `server.py` |
| `core/agent.py` | wires sessions, transcripts, focus, keypads, settings; pushes `status` and `feed`; brings a terminal to the front on `focus`; marks a finished session seen when its tab is in front |
| `core/tune.py` | model and effort sliders: reads and writes `model` / `effortLevel` in the shown session's project `.claude/settings.local.json` (applies to its next session) |
| `core/hooks.py` | where each session is in its turn (thinking, needs you, finished, error); always answers `{}` |
| `focus/` | the terminal of a session: `win.py` (window, Windows Terminal tab by UI Automation), `mac.py` (Terminal/iTerm2 tab by tty, tmux), `procs.py` (finds the Claude Code process of a session started before Keypad, by folder) |
| `updater.py` | checks GitHub releases, downloads the installer for this OS, verifies its SHA-256, starts it (silent setup on Windows, a small script on macOS) and quits; installed builds only |
| `core/stats.py` | health counters (hook times, tab switches, reconnects) shown by `keypad status` |
| `core/sessions.py` | session registry, key slots, the words the keypad shows (`PHASES`), which session is shown |
| `core/transcript.py`, `core/markdown.py` | follow a session's transcript file; lay Claude's Markdown out for the screen |
| `device/hub.py` | finds (mDNS), dials, supervises keypads; firmware update |
| `device/pairing.py` | USB setup: scans ports only while a keypad is being set up; provisions Wi-Fi and the key |
| `device/links.py`, `secure.py` | USB serial and Wi-Fi transports; handshake and AES-GCM framing |
| `claudecfg.py` | adds and removes our hooks in `~/.claude/settings.json` (backup first, only our entries) |
| `tray.py`, `trayicon.py`, `trayos.py`, `dialog.py`, `service.py` | tray menu, OS workarounds, native pop-ups (also the keypad setup), login item |

## Firmware (`firmware/src`)

It draws what the host sends (the state icons are animated on the keypad) and owns navigation. `app` (messages, keys, state) · `ui` (all drawing) · `link` (Wi-Fi, mDNS, TCP) · `crypto` · `input` (matrix, encoder) · `ota` · `store` (NVS) · `power` · `text` (word wrap, glyph mapping).

## Flows

- **Feed.** The agent polls each session's transcript file (0.3 s). The selected session's transcript is sent to each keypad as a `feed` whenever it changes. Thinking, tool output and file contents are never read into it.
- **State.** Hooks mark a turn's start, a request waiting for you, the end and failures; the transcript adds the running tool, open subagent calls (Task/Agent without a result) and background jobs (`run_in_background` calls until their `<task-notification>`). A finished turn stays *done* until its terminal tab is in front on the PC (checked every second) or a key brings it there.
- **Focus.** A key sends `focus`; the agent finds the session's terminal from its locator (parent processes from the SessionStart hook, or found by folder for older sessions) and brings it to the front. Only a key press does this.
- **Pairing.** Only over USB: the host sends Wi-Fi credentials, its id and a new 32-byte key; the keypad stores them in NVS. The host then finds the keypad by mDNS (last IP as fallback) and connects. USB ports are opened only while a keypad is being set up (tray -> Add keypad…).
- **Login item.** launchd job / Task Scheduler task running `keypad tray --quiet`; restarted a minute after a crash, not after *Quit*.

## Security

| Rule | Where |
|---|---|
| Nothing is decided | every hook returns `{}` at once; the keypad sends no input to Claude Code and no setting changes permission modes |
| Focus | the PC focus changes only on a key press; Windows Terminal tabs are selected through UI Automation, macOS terminals through AppleScript (macOS asks once for permission) |
| Pairing needs the cable | `provision` is accepted over USB only; `unpair` over USB or from the paired host |
| Wi-Fi link | the host connects out; the keypad accepts only its paired host id; HKDF-SHA256 keys from the pairing key and both nonces; AES-256-GCM with implicit counters, so a forged, replayed or reordered frame ends the session |
| Local API | loopback only, requires the token in `agent.json`. Any program running as your user can read that file; that is the boundary |
| Private files | `state.json` (pairing keys), `agent.json`, `settings.json` backups: mode 0600 on macOS. On Windows they rely on the per-user `%APPDATA%` ACL (other non-admin accounts cannot read them). `config.json` holds no secrets |
| What reaches the device | your prompts, Claude's text, tool names with a one-line summary, error lines. `core.text.redact` hides common secret patterns (`api_key=…`, `sk-…`, `ghp_…`, `AKIA…`); it is best effort, not a guarantee |
| Installer scope | touches only our hook entries (and removes the `CLAUDE_CODE_STOP_HOOK_BLOCK_CAP` older versions set); backs up `settings.json` (keeps 5) |

## Failure behaviour

| Failure | Result |
|---|---|
| keypad unplugged, out of range, agent not running | the hook returns `{}` in milliseconds; Claude Code is unaffected |
| keypad reboots | the host sends the sessions again on reconnect |
| a terminal cannot be found | the keypad shows a toast; `keypad status` counts it |
| an update download does not match its checksum, or has none | it is deleted and refused; the tray says the update failed |
| a firmware update does not come back (no reconnect in 60 s, or the old version) | the tray reports the update as failed |
| another computer holds the keypad | the tray says who; dialing slows to every 15 s; *Use keypad here* takes it over |
| transcript format not recognized | the feed stays empty; `keypad status` shows `unreadable`; one log line |
| host and keypad protocol versions differ | the tray says to flash the keypad over USB |
