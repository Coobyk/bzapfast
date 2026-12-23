# ZapFast's Blood frontend

A native [Blood](https://blood-lang.org) window that draws ZapFast and talks
to the existing Rust worker through `zapfast-bridge`. This is the first slice
of the move to Blood: the view and its state are Blood, the worker (link,
archive, WhatsApp protocol) is still Rust behind a narrow JSON boundary that
shrinks as more of the app moves over.

## Run

```sh
# Build the Rust side: the worker and the bridge binary.
cargo build --bin zapfast-bridge

# In `blood/`, build and run the Blood window (Blood 0.0.20).
blood build -o /tmp/zapfast-ui
ZAPFAST_BRIDGE=../target/debug/zapfast-bridge /tmp/zapfast-ui

# No linked account? The bridge can serve canned chats.
ZAPFAST_BRIDGE=../target/debug/zapfast-bridge ZAPFAST_BRIDGE_ARGS=--mock /tmp/zapfast-ui
```

If the Blood cache is not writable, point `XDG_CACHE_HOME` at a temp folder
for the `blood` commands. Some setups also need `BLOOD_CC` to a clang wrapper
that drops `-fno-gnu-inline-asm`, which `pkg/ui`'s Linux C sources need.

Environment:

- `ZAPFAST_BRIDGE` — path to the bridge binary (default: `zapfast-bridge` on
  `PATH`).
- `ZAPFAST_BRIDGE_ARGS` — space-separated arguments for it (e.g. `--mock`).
- `ZAPFAST_BRIDGE_DIR` — folder with `events.ndjson` and `commands.ndjson`
  (default: `<tmp>/zapfast-blood`).

## Layout

- `src/protocol.blood` — the NDJSON wire types and command encoders.
- `src/state.blood` — `State`, chat/message updates and line buffering.
- `src/view.blood` — the two-pane window (chat list, conversation, composer).
- `src/bridge.blood` — starts the bridge and reads/appends its files.
- `src/main.blood` — the frame loop, message handling and timer.

## Wire protocol

One JSON object per line.

Bridge → UI events:

| `event` | payload | meaning |
| --- | --- | --- |
| `chats` | `chats: [ChatRow]` | full chat list, newest first |
| `messages` | `chat`, `messages: [MessageRow]` | one chat's page |
| `link` | `status` | `starting`, `unlinked`, `connecting`, `connected`, `disconnected`, `logged_out`, `failed` |
| `error` | `status` | a human-readable failure |

UI → bridge commands:

| `cmd` | payload | meaning |
| --- | --- | --- |
| `open_chat` | `chat` | load and mark read |
| `send_text` | `chat`, `text` | send a text message |
| `mark_read` | `chat` | mark read |
| `shutdown` | | quit the bridge |

Both sides are driven by the same rule: only data the view can draw crosses
the boundary; no keys, protobufs or raw WhatsApp payloads do.

## Tests

```sh
cd blood && blood test
```

`state.blood` and `protocol.blood` cover decoding, chat/message application,
line splitting across reads and the send path. `src/bridge.rs` in the Rust
crate covers the other side of the same wire format.

## Roadmap: moving more of ZapFast into Blood

The bridge is intentionally narrow so pieces can move over one at a time:

1. **Frontend** (now): Blood owns the window, the chat list, the transcript
   and the composer; Rust owns everything behind the JSON boundary.
2. **Shared view logic**: move pure data shaping (summaries, markup, time
   formatting, list ordering/filters) into Blood and drop it from the bridge
   events.
3. **Local state**: drafts, starred messages, pins, filters and search read
   from the archive can be served as data and driven from Blood.
4. **Worker features**: the plain archive layers (settings, labels, drafts)
   and simple maintenance work can be ported once the Blood SQLite package can
   open the encrypted archive; the protocol (whatsapp-rust) stays where it is.
5. **Shell**: window chrome, theme/palette, tray and notifications.
