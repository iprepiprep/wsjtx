# Project Plan — WSJT-X Remote Web UI

> **Port status.** These documents were written for the WS fork (WSJT-X Improved 3.2.0), where the features below were first built. They are carried over here as the design for porting those features into this repository one step at a time. Ported so far, each behind a CMake option that is ON by default: the browser UI of SAD Part 1 (`FEATURE_REMOTE_WEB_UI`) and the first slice of the split of SAD Part 2, the dial frequency through `rig.exe` (`FEATURE_RADIO_LINK`). The antenna-tuner (ATU) control is ported as well, behind `FEATURE_AUTO_ATU`. Not ported: the ALC reading, which needs rig-control additions that exist only in the WS fork.

## Goal
Deliver the remote browser UI from [URS.md](URS.md) using the in-process architecture in [SAD.md](SAD.md), built as thin, independently shippable phases — each usable on its own and lower-risk than one large change.

## Approach
One vertical slice at a time: observe a little more live state, add a little more control, then secure and harden. The local desktop UI stays untouched throughout.

## Phases

| Phase | Delivers | Value | Status |
|---|---|---|---|
| 0 — Proof of concept | In-process server streams live Rx telemetry (decode progress + audio level) to a browser | Proves the observe → stream → render path with no disruption to the app | Done in WS, not ported |
| 1 — Monitoring dashboard | Full read-only view: decodes (band + RX-window) and station status; full snapshot on connect | Remote situational awareness; confirms the event model end to end | |
| 2 — Secure access | Encrypted transport, authentication, enable/expose opt-in, one-controller / many-observer model | Safe to use beyond the local host; prerequisite for any control | |
| 3 — Operating control | Start QSO from CQ; TX enable / halt / tune; message select; free text; mode / frequency / offset; log QSO | Actually operate the station remotely | |
| 4 — Waterfall | Real-time spectrum + S-meter in the browser | Band awareness and clear-slot selection — the core of running digital modes | |
| 5 — Hardening | Certificate setup, read-only settings view, reconnect / resume, behaviour under slow links | Production readiness | |

## Sequencing
- Control (3) and waterfall (4) depend on the event and transport foundation from phases 1–2; security (2) precedes any network exposure.
- Natural stop points: a monitor-only deployment ends at phase 1–2.

## Key risks
- **Waterfall fidelity & load** — real-time spectrum must match the local display without flooding slow links.
- **Transport security** — encrypted browser transport is a firm requirement, delivered in phase 2.
- **Non-interference** — streaming and control must never perturb decode timing or the local UI.

## Progress tracker
UI features (excluding the top menu). `[x]` = wired to wsjtx.exe / working in this repository, `[ ]` = not yet. All items start unchecked here; several were already working in the WS fork and are marked "(WS)".

**Status bar**
- [ ] Tx/Rx status (WS)
- [ ] Rx / decode progress bar (WS)
- [ ] Mode label (WS)
- [ ] Decode count (WS)
- [ ] Last Tx message (WS)
- [ ] T/R countdown · watchdog (WS)

**Decode panes**
- [ ] Band Activity list (WS)
- [ ] Rx Frequency list (WS)
- [ ] Decode highlighting (WS: CQ done client-side; worked-before pending)

**Waterfall**
- [ ] Spectrum / waterfall display (WS)
- [ ] Waterfall controls (palette, gain/zero, bins, start, avg, flatten/ref) (WS)

**Band / mode**
- [ ] Band change buttons (WS)
- [ ] Signal strength bar (Rx meter) (WS)
- [ ] Band selector + rig status (WS)
- [ ] Mode buttons (FT8 / FT4 / Q65 / …) (WS)
- [ ] Noise blanker

**Dial / QSO / clock**
- [ ] Dial frequency (WS)
- [ ] UTC clock (WS)
- [ ] DX Call / DX Grid (WS)
- [ ] Azimuth / distance (WS)
- [ ] Lookup / Add / Ignore

**Tx audio**
- [ ] Tx / Rx audio offset (Hz)
- [ ] F Tol · Report · T/R · Submode
- [ ] Tx even/1st

**Tx messages**
- [ ] Tx1–6 generated messages
- [ ] Next / Now (select + send)
- [ ] Free text
- [ ] Fox / DXpedition queue
- [ ] Band-hopping schedule

**Actions**
- [ ] Enable Tx / Halt Tx
- [ ] Tune
- [ ] Monitor
- [ ] Decode
- [ ] Log QSO
- [ ] Stop · Erase · Clear Avg

**Power**
- [ ] Tx power

