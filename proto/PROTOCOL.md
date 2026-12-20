# Wire protocol v5

One message = one JSON object with a `t` field. Wi-Fi is the working link; USB is for setup.

| Transport | Used for | Framing | Security |
|---|---|---|---|
| Wi-Fi, TCP port 7470 | everything | `u16` big-endian length + payload | pairing key, per-session AES-256-GCM |
| USB CDC (VID `0x303A`) | setup: `hello`, `provision`, `unpair` | one JSON object per `\n`-terminated line | the cable |

Limits: host → device ≤ 16000 bytes per message, device → host ≤ 1024. Larger messages, non-objects, messages without `t` and unknown `t` are dropped and counted. Each side ignores fields it does not know.

## Discovery and pairing

- The keypad advertises mDNS `_ckeypad._tcp` on 7470. Instance name = its id (`kp-` + last 3 MAC bytes, hex). TXT: `id`, `fw`, `v=5`, `paired=0|1`.
- The host connects to the keypad, only to ids it has paired, using mDNS and the last known IP as fallback.
- Pairing is over USB only: `provision` carries Wi-Fi credentials, the host id and a fresh random 32-byte key; the keypad stores them in NVS and then accepts Wi-Fi connections only from paired hosts with their keys. A keypad holds up to 3 hosts (one Wi-Fi network, shared) and serves one at a time; `provision` from another computer adds it, and the Wi-Fi credentials of the latest `provision` apply.
- The host opens USB ports only while a keypad is being set up.

### Secure channel

```
host   -> {"t":"hi","v":5,"host":"<host id>","n":"<16-byte nonce, hex>"}     plain frame ("take":1 added to replace another host)
device -> {"t":"hi","v":5,"id":"kp-3fa21c","n":"<16-byte nonce, hex>"}       plain frame
          or {"t":"no","code":"busy","why":"...","host":"Work PC"} and close
okm   = HKDF-SHA256(ikm = key, salt = nonce_host || nonce_device, info = "keypad v3", L = 64)
k_h2d = okm[0:32]   k_d2h = okm[32:64]
later frames = AES-256-GCM(k_dir, nonce = 4 zero bytes || u64 BE counter, plaintext = JSON)
```

`no.code` is one of `bad_hello` (protocol version), `not_paired`, `other_host` (paired, but not with this host), `busy` (another host holds the keypad; `host` is its name) and `bad_nonce`; `why` says the same in words. A second host gets `busy` while the first has been heard from in the last 6 s, unless it sends `take`; the same host reconnecting always replaces its old session. Older firmware sends only `why`.

`info` is a fixed label. Counters start at 0 per direction and are never sent; a frame that fails to decrypt closes the connection (wrong key, replay, reorder). The keypad keeps an authenticated session until another client completes a handshake, so an unauthenticated connection cannot drop the real host.

## Host → device

```json
{"t":"hello","v":5,"host":"MacBook","time":1727712000}
{"t":"ping"}
{"t":"settings","brightness":80,"name":"Desk keypad","face":0,"sound":true,"full":false}   face: 0 spark, 1 blob, 2 clawd, 3 vocaloid; full: always 100%, never dims; all three optional
{"t":"status","sessions":[{"id":"abc12345","slot":0,"project":"api","name":"Fix tests","state":"tool","title":"Running",
 "detail":"pytest","since":42,"ago":1,"mode":"acceptEdits","sub":2,"bg":1}],"sel":"abc12345"}
                                                         "ask":"7" on an attention session: a permission request the keypad may answer
{"t":"feed","sid":"abc12345","full":[{"k":"u","t":"fix the tests"},{"k":"c","t":"Running the tests first."},{"k":"t","t":"Bash(pytest)"}]}
{"t":"demo","ms":40000}                                  the home face steps through every state (preview; a key ends it)
{"t":"toast","text":"Claude finished: api","level":"ok","ms":4000}
{"t":"provision","ssid":"Home","pass":"...","host":"h-5c1e2a9b","key":"<64 hex>","name":"Desk keypad"}   USB only
{"t":"unpair"}                                           USB: forget every host and the Wi-Fi; over Wi-Fi: forget this host only
{"t":"ota_begin","size":1234567,"md5":"<32 hex>"}        Wi-Fi only
{"t":"ota_data","off":0,"d":"<base64, <= 2048 bytes raw>"}
{"t":"ota_end"}
```

**status.** Sent whenever something changes. At most 8 sessions. `slot` (0-7) is the session's key (1-8); it stays the same while the session lives. `state` is one of `idle`, `thinking`, `tool` (`title` is the verb, `detail` the call), `agent` (one subagent running), `swarm` (two or more, `sub`), `background` (the turn is over, `bg` jobs still run), `attention` (Claude Code waits for you: a permission prompt or a question, `title` says which), `done` (finished, not yet looked at on the PC), `error` (the turn failed). `since` is seconds since the turn started, `ago` seconds since the session last did something, `mode` the Claude Code permission mode, `name` the session title (terminal tab). `sel` is the session shown: the host picks the one that needs you most, else the latest activity (not more than once every 4 s), and a session chosen on the keypad holds for 10 s against plain activity.

**feed.** The transcript of the session `sel`, oldest first, always whole (`full`). Sent after every connect, when `sel` changes and when the transcript changes. A feed for any other session is ignored. Entry kinds: `u` your prompt (≤ 2000 bytes), `c` Claude's text (≤ 8000), `t` tool call, `r` error. The host drops the oldest entries until the text fits the keypad's 12000-byte buffer and the message fits the limit. Claude's Markdown is already laid out for the screen (`host/keypad/core/markdown.py`) with three style markers: `\u0001` toggles bold, `\u0002` code, `\u0003` dim.

### Keys

```
[1] [2] [3] [4]          home: key N shows the session on key N; the same key again brings its terminal to the front
[5] [6] [7] [8]          knob: turn = previous / next session, press = bring the shown session to the front, hold = transcript
                         transcript: knob scrolls, 5 back, 7 bring to front, 1 brightness, 8 finished alert
                         permission request (shown session has `ask`): 7 allow, 5 deny
```

A permission request with `ask` shows [7 Allow] [5 Deny]; the key sends `answer` with that `ask` id (keys within 0.7 s of it appearing are ignored). The host holds Claude Code's PermissionRequest hook until then, and lets the terminal ask instead when no keypad is connected, when you type in that session's terminal while it is in front, when the session moves on, or after 600 s. Showing a session sends `session`; bringing it to the front sends `focus`; the host brings that session's terminal window (and tab, where the terminal allows it) to the front, and says so with a toast if it cannot.

## Device → host

```json
{"t":"hello","v":5,"id":"kp-3fa21c","fw":"5.0.0","name":"Desk keypad","paired":true,
 "wifi":{"state":"up","ssid":"Home","ip":"192.168.1.40","rssi":-51},"bat":87}
{"t":"pong","bat":87,"wifi":"up","rssi":-51}
{"t":"session","sid":"9f0e1d2c"}               show this session (and hold it for a while)
{"t":"focus","sid":"9f0e1d2c"}                 bring its terminal to the front
{"t":"seen","sid":"9f0e1d2c"}                  it has been looked at (a finished turn no longer waits)
{"t":"answer","sid":"9f0e1d2c","ask":"7","yes":true}  allow (true) or deny (false) the permission request `ask`
{"t":"act","a":"bright"}                       "bright" (step the brightness) or "alert" (finished toast on/off)
{"t":"provisioned","ok":true}                  USB only
{"t":"ota","off":2048}                         ack per chunk; "ok":false,"err" on failure; "ok":true|false after ota_end
```

`bat` is a percentage; -1 = unknown or on USB power. Battery and Wi-Fi state travel only in `hello` and `pong`.

## Liveness

- The host opens the connection and sends `hello`; the keypad answers with its own. Nothing else is accepted before that.
- The host pings every 2 s. The keypad shows *Waiting for your computer* after 6 s without host traffic; the host drops the link after 8 s without keypad traffic and reconnects.
- On (re)connect the host sends `hello`, `settings`, `status`, `feed` and the active `screen`.
- Both sides must speak the same `v`, otherwise the host logs "incompatible keypad" and the tray says to flash it over USB. Adding fields or message types does not bump `v`.

## Safety rules

- **No acks.** TCP plus counters: frames arrive once, in order, or the link ends. A frame leaves in one write; if the write is cut short the session ends.
- **Only a key decides.** Every hook answers "no decision" at once except PermissionRequest, which waits for a yes / no key on the keypad and otherwise falls back to the terminal's own prompt. The keypad never types into Claude Code.
- **The PC never changes focus by itself.** Only a key on the keypad (or the tray menu) brings a terminal to the front.
