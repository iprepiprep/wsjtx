# URS — WSJT-X Remote Web UI

> **Port status.** These documents were written for the WS fork (WSJT-X Improved 3.2.0), where the features below were first built. They are carried over here as the design for porting those features into this repository one step at a time. Ported so far, each behind a CMake option that is ON by default: the browser UI of SAD Part 1 (`FEATURE_REMOTE_WEB_UI`) and the first slice of the split of SAD Part 2, the dial frequency through `rig.exe` (`FEATURE_RADIO_LINK`). The antenna-tuner (ATU) control is ported as well, behind `FEATURE_AUTO_ATU`. Not ported: the ALC reading, which needs rig-control additions that exist only in the WS fork.

## Purpose
Operate and monitor a WSJT-X digital-mode station from a web browser on another device, while the desktop application keeps running on the shack host.

## Context
`wsjtx.exe` runs on the shack PC (radio, audio, decoders, desktop UI). It additionally serves a remote browser UI. Local and remote run at the same time over one shared session.

## Users
- **Remote operator** — monitors and controls from a browser.
- **Local operator** — uses the existing desktop UI.
- **Observer** — read-only remote viewer.

## Requirements

**Monitor** — the remote operator shall see:
- Live decodes — band activity and the receive-frequency window.
- The waterfall / spectrum, in real time.
- Station status — dial frequency, mode, TX/RX, decode progress, receive-audio level, watchdog.

**Operate** — the remote operator shall be able to:
- Start a QSO from a decoded CQ.
- Control transmit — enable/disable, halt, tune, choose the outgoing message, send free text.
- Set mode, frequency, and RX/TX offset.
- Log a QSO.

**Configure**
- View station settings (read-only in v1).

**Sync**
- Local and remote reflect the same state; a change on one appears on the other.

## Reply by double-click
- RDC-1 — The remote UI shall allow a displayed decode to be double-clicked with the left mouse button.
- RDC-2 — On a left double-click of a displayed decode, the remote UI shall pass the event to WSJT-X for processing.

## Bidirectional control sync
- SYN-1 — Every remote control that corresponds to a desktop (WSJT-X) control shall be operable from the remote UI, and the remote operation shall take effect on WSJT-X.
- SYN-2 — When the value or state of such a control changes on WSJT-X, the remote UI shall update that control to the new value.
- SYN-3 — When the value or state of such a control changes on the remote UI, WSJT-X shall update the corresponding control to the new value.
- SYN-4 — After a change on either side, the remote UI and WSJT-X shall converge to the same latest value.
- SYN-5 — The remote UI shall reflect the latest WSJT-X value of a control even after the remote operator has previously adjusted that control.

## Safety
- SAF-1 — If all remote clients disconnect, the WSJT-X shall halt transmit — disable auto-transmit and stop any transmission in progress — 2 minutes after the last disconnection, unless a remote client reconnects first.

## Antenna tuner (ATU) control
Scope: a single control, in both the remote UI and the desktop UI, that both switches the radio's antenna tuner on/off and starts a tuner tune cycle. "Enabled" means the antenna tuner is switched on; "disabled" means it is switched off (bypassed); "tuning" means a tune cycle is in progress.

- ATU-1 — The remote UI and the desktop UI shall each present a single control, labelled "ATU", for the radio's antenna tuner.
- ATU-2 — A left (primary) button press on the ATU control shall toggle the antenna tuner between enabled and disabled.
- ATU-3 — A right (secondary) button press on the ATU control shall start an antenna-tuner tune cycle.
- ATU-4 — The ATU control's actions shall not depend on how long the button is pressed.
- ATU-5 — While the antenna tuner is enabled and no tune cycle is in progress, the ATU control shall use the same appearance as the Monitor control in its active (green) state.
- ATU-6 — While the antenna tuner is disabled and no tune cycle is in progress, the ATU control shall use the same appearance as the Monitor control in its inactive (default) state.
- ATU-7 — While a tune cycle is in progress, the ATU control shall be shown in red.
- ATU-8 — The tuning (red) appearance shall take precedence over both the enabled (green) and the disabled (default) appearances.
- ATU-9 — When a tune cycle ends, the ATU control shall return to the enabled (green) or disabled (default) appearance according to the antenna tuner's current state.
- ATU-10 — The ATU control shall reflect the antenna tuner's actual current state as reported by the radio, including state changes made outside the remote UI.
- ATU-11 — When the connected radio does not support antenna-tuner control, the ATU control shall be unavailable for operation.

## Qualities
- **Parity** — remote shows the same live state as local, with low latency.
- **Fidelity** — the remote UI reflects the **actual current state of the WSJT-X**, never a cached or locally-fabricated version; with no connection it shows no data (not stale or default values).
- **Concurrency** — local and remote active together; one controller, others observe; control is transferable.
- **Security** — off by default; opt-in to enable and to expose on a network; encrypted and authenticated.
- **Non-intrusive** — never disturbs decoding, timing, or the local UI; no effect when unused.
- **Reach** — any standard browser (desktop/tablet/phone); no install.

## Assumptions & exclusions
- One radio per running instance.
- Decoding and DSP behaviour are unchanged; the remote UI observes and drives existing function.
- The operator provides network reachability (LAN/VPN).
- Out of scope (v1): editing persistent settings remotely; multi-radio aggregation.
