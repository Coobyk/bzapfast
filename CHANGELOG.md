# Changelog

Notable changes to bzapfast (the Blood rewrite of ZapFast). Earlier releases
are listed on the [releases page](https://github.com/Coobyk/bzapfast/releases).

## 0.0.35 - 2026-12-28

### Fixed

- A linked account now opens straight into the app instead of the "Connecting
  to WhatsApp" linking screen, and reconnecting no longer drops back to it.

## 0.0.34 - 2026-12-28

### Changed

- A left navigation rail (Chats, Calls, Updates, Communities, Settings) and
  a chat header with the chat's avatar initial, closer to ZapFast's layout.

## 0.0.33 - 2026-12-28

### Changed

- The chat list uses the ported chat row (unread badge, time, pin/archive
  markers).

### Added

- Pairing log lines for history sync bundles and failed message decryption,
  to track down why the chat list can stay empty after linking.

## 0.0.32 - 2026-12-27

### Added

- A Copy diagnostics button on the Settings page, so the pairing log can be
  copied after logging in.

## 0.0.31 - 2026-12-27

### Added

- An in-app file picker: the composer's "Attach a file" button browses folders
  instead of typing a path.

### Changed

- Empty conversation and chat-list hints; the composer is hidden with no chat
  selected.

## 0.0.30 - 2026-12-27

### Changed

- Redesigned the frontend on pkg/ui: a title bar with nav pills, a chat
  sidebar with search and rows, message bubbles in the conversation, a
  composer card, card-styled settings sections, and a login card.

## 0.0.29 - 2026-12-27

### Changed

- Removed BloodUI. The frontend is back on the `pkg/ui` retained widget
  toolkit (`main.blood` / `view.blood`), with the BloodUI files and the
  embedded Geist font dropped.

## 0.0.28 - 2026-12-27

### Fixed

- The signed prekey signature now covers libsignal's 33-byte serialized key
  (`0x05` + the public key) instead of just 32 bytes, so WhatsApp accepts the
  device during linking. Existing device files are re-signed on load.

## 0.0.27 - 2026-12-27

### Fixed

- Device props are back to the default `UNKNOWN` platform and QR client type
  `9`. With the Chrome profile the server switches QR linking to a passkey
  prompt (`passkey_prologue_request`) instead of sending `pair-success`, which
  bzapfast does not speak, so the link always failed. The default profile
  makes the server send `pair-success` directly, which 0.0.25 now answers.

## 0.0.26 - 2026-12-27

### Fixed

- Device linking announces the current WhatsApp Web build revision, read from
  `web.whatsapp.com/sw.js` on connect (with the compiled-in stamp as a
  fallback). WhatsApp silently refuses to link a device that advertises an
  outdated web build, which showed as "Couldn't link device" with no
  `pair-success` ever arriving.

## 0.0.25 - 2026-12-27

### Fixed

- QR pairing never answered the server's `pair-success`: the generic
  `encrypt` IQ handler consumed every such IQ, including the pairing reply
  that is not one of our own pending requests, so the server dropped the
  stream with `stream:error 500/503` and the phone said it could not link
  the device.

## 0.0.24 - 2026-12-27

### Changed

- The BloodUI frontend now shapes text with the bundled Geist font instead
  of BloodUI's tiny embedded monospace face.
- The login QR code is rendered one bitmap pixel per device pixel, so it is
  no longer blurry when scaled up.

## 0.0.23 - 2026-12-27

### Changed

- The Blood frontend now draws with BloodUI instead of the old `pkg/ui`
  retained widget toolkit: login (with a QR bitmap), chats, settings, calls,
  updates and communities all run on the new renderer, with field editing,
  click dispatch and clipboard diagnostics wired.

## 0.0.22 - 2026-12-27

### Changed

- The device props and QR client type now announce Chrome (platform CHROME,
  QR type `1`) like stock WhatsApp Web clients, instead of UNKNOWN/`9`.

## 0.0.21 - 2026-12-27

### Added

- Diagnostics: log when a serve loop ends and when a connect attempt returns,
  to explain reconnects that arrive without a `socket closed` line.

## 0.0.20 - 2026-12-27

### Added

- The login screen shows the running version (`bzapfast 0.0.20`) at the bottom.

## 0.0.19 - 2026-12-27

### Added

- Diagnostics: a stanza that fails to decode or decrypt is logged (`recv
  unmarshal failed` / `recv decrypt failed`), and `stream:error` lines list
  their child element names.

## 0.0.18 - 2026-12-27

### Fixed

- The keepalive ping is sent in the `w:p` namespace like WhatsApp Web. Using
  `urn:xmpp:ping` made the server answer with `stream:error 500/503` on the
  first keepalive and close the pairing socket, so the phone could not link.

## 0.0.17 - 2026-12-27

### Added

- The pairing log records the dial result and the dial error text, and each
  received stanza's `from`.

## 0.0.16 - 2026-12-27

### Fixed

- The login QR draws with crisp edges: the mesh triangles use the sharp-edge
  coverage rule, so module and triangle edges no longer show seams.

### Added

- **Copy diagnostics** is always on the login screen (QR and pairing states
  included), and the copied text names the current login/link state.
- The pairing log records connection milestones: dial, handshake, every
  received stanza, acks and socket closes.

## 0.0.15 - 2026-12-27

### Changed

- Moved to the Blood 0.0.24 toolchain (`workspace.blood`, `package.lock`, CI).

### Fixed

- Answer the server's `urn:xmpp:ping` IQ with a pong, and keep the client
  keepalive running from connection start, so the pairing socket is no longer
  closed after about 43 seconds.
- The login QR is painted as a triangle mesh (`View.tris`): Blood 0.0.24 caps a
  canvas at 128 triangles and the QR's module runs need more, so only its top
  band was drawn.

### Packaging

- The release workflow now generates `SHA256SUMS` for the installers and ships
  `verify-release.sh` alongside them.

## 0.0.14 - 2026-12-26

### Added

- A **Copy diagnostics** button on the login screen when pairing fails: one
  click copies the pairing log to the clipboard, headed with the app version.
- `pair.log` starts with a `# bzapfast <version> pair.log` header so a shared
  log names the build that wrote it.

## 0.0.13 - 2026-12-26

### Fixed

- Device linking: acknowledge WhatsApp's `companion_reg_refresh` notification,
  rotate the ADV secret and re-render the QR. Without this the server never
  sent `pair-success` and the phone showed "Couldn't link device".
- Complete the post-connection steps like WhatsApp Web: upload the signed
  prekey and one-time prekeys, leave passive mode (`<active/>`), and decrypt
  incoming prekey messages built on a one-time prekey.
- Keep the self-signed device identity and LID from `pair-success`; omit the
  account signature key from the pairing ACK, use the companion device-signature
  prefix, and answer pairing errors with an `<error>` child.
- Presence and keepalive pings are sent only after the server accepts the
  connection (`<success>`).

## 0.0.12 - 2026-12-26

### Added

- The login screen shows why pairing failed (`Couldn't link: <reason>`).

## 0.0.11 - 2026-12-26

### Fixed

- QR payload and login payload match whatsapp-rust / WhatsApp Web: the
  `https://wa.me/settings/linked_devices#` deep link, the OtherWebClient (9)
  client type, `<ib><unified_session/></ib>` telemetry after connecting, and
  `lidDbMigrated` in the login payload.
