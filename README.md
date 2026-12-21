# Keypad

A desk monitor and tab switcher for [Claude Code](https://claude.com/claude-code). A small color screen shows what your sessions are doing with an animated Claude icon (thinking, running a tool, agents, background work, needs you, finished); the session that needs you comes to the front, and a key brings its terminal tab up on the PC. It talks to the PC over Wi-Fi (USB is for power, pairing and flashing). macOS and Windows.

![All keypad screens, animated](docs/img/demo.gif)

## Keys

| | Does |
|---|---|
| 1-8 | show the session on that key; the same key again brings its terminal tab to the front |
| knob turn | previous / next session (in the transcript: scroll) |
| knob press | bring the shown session's terminal tab to the front |
| knob hold | full-screen icon → details card → transcript → icon |
| transcript: 5 / 7 / 1 / 8 | back / bring to front / brightness / "finished" alert on or off |

## What it does

- **States at a glance:** each session is one of *idle, thinking, tool, agent, swarm* (several subagents), *background* (jobs still running after the turn), *needs you* (a permission prompt or a question), *finished* (not looked at yet), *error*. Each has its own color, shape and animation.
- **The right session in front:** the session that needs you most is shown; otherwise the latest activity (no flicker: at most one switch every 4 s, and a session you picked holds for 10 s).
- **Tab switching:** Windows brings the terminal window up and, in Windows Terminal, selects the session's tab; macOS selects the tab in Terminal and iTerm2 (and the pane in tmux), other terminals come to the front as an app. VS Code: the window only. The PC never changes focus by itself.
- **Hands off Claude Code:** the hooks only report; they answer nothing and never make Claude Code wait.

## Install

**macOS 12+:** open `Keypad-<version>.dmg`, drag Keypad to Applications, open it. Builds are not notarized: *System Settings → Privacy & Security → Open Anyway* once, and allow *Local Network*.

**Windows 10/11:** run `Keypad-<version>-setup.exe` (no admin rights; *More info → Run anyway* if SmartScreen warns).

Keypad starts at login and lives in the menu bar / notification area. First run:

1. Click **Connect** to add its hooks to `~/.claude/settings.json` (backed up first). Restart open Claude Code sessions.
2. Flash the keypad once over USB (`make flash`, see [docs/DEVELOPMENT.md](docs/DEVELOPMENT.md)). Later updates: tray → your keypad → *Update firmware* (Wi-Fi).
3. Plug the keypad in with USB, tray → **Add keypad…**. Three pop-ups ask for a name, the 2.4 GHz Wi-Fi network and its password. When it says the keypad is connected over Wi-Fi, unplug the cable.

A keypad can be paired with up to three PCs and serves one at a time (see below). One PC can use several keypads.

Build the keypad: [docs/HARDWARE.md](docs/HARDWARE.md). Everything it does, and how far each part has been checked: [docs/FEATURES.md](docs/FEATURES.md).

## Settings

Tray → *Options*, or edit `config.json` (reloaded on save). Set `KEYPAD_LOG=debug` for a more detailed log.

| Key | Default | Meaning |
|---|---|---|
| `behavior.notify_when_finished` | true | a toast lights the keypad up when Claude finishes in a tab you are not looking at |
| `behavior.auto_update` | true | installed builds update themselves from the project's GitHub releases (see below) |

**Updates.** An installed Keypad checks the latest GitHub release a minute and a half after it starts and then every 6 hours. With `auto_update` on, it downloads the installer for your OS, checks its SHA-256 against the digest GitHub publishes for the file, and installs it: on Windows the setup runs silently, on macOS the app is replaced from the disk image and reopened. With it off, the tray shows *Update to x.y.z…*. Tray → Advanced → *Check for updates…* checks on demand. A development checkout never updates itself. Only HTTPS requests to GitHub are made.

A keypad can be paired with up to three computers (one Wi-Fi network); one holds it at a time. A second computer is told who has it; tray -> your keypad -> *Use keypad here* takes it over. `keypad status` also shows health counters: reconnects, tab switches, hook times.

## Commands

`keypad tray` (default), `keypad agent` (no tray), `keypad install`, `keypad uninstall [--purge]`, `keypad status`, `keypad version`. `keypad hook <event>` is called by Claude Code.

## Files

| | macOS | Windows |
|---|---|---|
| settings, state (pairing keys), logs | `~/Library/Application Support/Keypad` | `%APPDATA%\Keypad` |
| hooks | `~/.claude/settings.json` | `%USERPROFILE%\.claude\settings.json` |
| login item | `~/Library/LaunchAgents/com.jameelhamdan.keypad.plist` | Task Scheduler task `Keypad` |
| program | `/Applications/Keypad.app/Contents/MacOS/keypad` | `%LOCALAPPDATA%\Programs\Keypad\keypad.exe` |

## Troubleshooting

| Problem | Try |
|---|---|
| *Waiting for your computer* | Keypad running (tray icon)? Same network? Paired? |
| A session is missing or does not switch | Tray → *Claude Code integration* ticked; restart the session (`keypad status` shows SWITCH per session) |
| Wi-Fi bars red | wrong password, or 5 GHz-only network: set up Wi-Fi again over USB |
| Paired, not found | same network; on macOS allow *Local Network*; `keypad status` |
| Anything else | tray → *Open logs folder* → `agent.log` |

Uninstall: macOS tray → *Uninstall Keypad…*, then trash the app. Windows: Apps & features. Settings and keys stay in the data folder unless you delete it (`keypad uninstall --purge`).

More: [architecture and security](docs/ARCHITECTURE.md) · [development](docs/DEVELOPMENT.md) · [wire protocol](proto/PROTOCOL.md)

## License

[MIT](LICENSE). Dependencies: [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md). Independent project, not affiliated with Anthropic; Claude and Claude Code are Anthropic's trademarks. Provided as is, without warranty.