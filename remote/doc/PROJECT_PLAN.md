# Project Plan — WSJT-X Remote Web UI

> **Port status.** These documents were written for the WS fork (WSJT-X Improved 3.2.0), where the features below were first built. They are carried over here as the design for porting those features into this repository one step at a time. Ported so far, each behind a CMake option that is ON by default: the browser UI of SAD Part 1 (`FEATURE_REMOTE_WEB_UI`) and the first slices of the split of SAD Part 2 (`FEATURE_RADIO_LINK`): through `rig.exe` the dial frequency, the antenna tuner, the waterfall and the signal meter. The round trip time of the link is shown in the status bar (`FEATURE_LINK_LATENCY`). See the progress tracker below for what is and is not built. The antenna-tuner (ATU) control is ported as well, behind `FEATURE_AUTO_ATU`. Not ported: the ALC reading, which needs rig-control additions that exist only in the WS fork.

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
Last updated 2026-12-11. Two parts: the browser UI (SAD Part 1) and the remote rig (SAD Part 2).

`[x]` = built in this repository, `[ ]` = not yet. "(checked)" means it was also run and seen working here; an `[x]` without it was carried over from the WS fork, where it worked, and has not been run again here. Nothing has been tried with a real radio or a real browser yet, except where noted.

### Browser UI (`FEATURE_REMOTE_WEB_UI`)
UI features of the page, excluding the top menu.

**Status bar**
- [x] Tx/Rx status (checked)
- [x] Rx / decode progress bar
- [x] Mode label
- [x] Decode count
- [x] Last Tx message
- [x] T/R countdown · watchdog

**Decode panes**
- [x] Band Activity list (checked)
- [x] Rx Frequency list
- [x] Decode highlighting (CQ done client-side; worked-before pending)

**Waterfall**
- [x] Spectrum / waterfall display (checked)
- [x] Waterfall controls (palette, gain/zero, bins, start, avg, flatten/ref)

**Band / mode**
- [x] Band change buttons (checked)
- [x] Signal strength bar (Rx meter)
- [x] Band selector + rig status
- [x] Mode buttons (FT8 / FT4 / Q65 / …)
- [ ] Noise blanker

**Dial / QSO / clock**
- [x] Dial frequency (checked)
- [x] UTC clock
- [x] DX Call / DX Grid
- [x] Azimuth / distance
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
- [x] Antenna tuner: on/off and tune cycle (`FEATURE_AUTO_ATU`) (checked)
- [ ] Monitor
- [ ] Decode
- [ ] Log QSO
- [ ] Stop · Erase · Clear Avg

**Power**
- [ ] Tx power
- [ ] ALC meter (not ported from WS)

**Access**
- [ ] Encrypted transport
- [ ] Authentication
- [ ] Off by default, with a setting to switch it on (it is always on when built in)
- [ ] One controller / many observers

**Tests**
- [ ] The WS browser test scripts

### Remote rig (`FEATURE_RADIO_LINK`): wsjtx.exe ↔ rig.exe
The operations are those of the radio link in SAD Part 2 (L1 to L7).

**L7 Connection**
- [x] Connect, greeting with version check, reconnect after a loss (checked)
- [x] Link watch with round trip time (checked)
- [x] Round trip time in the status bar of wsjtx (`FEATURE_LINK_LATENCY`) (checked, on one PC only)
- [ ] Authentication
- [ ] Encryption
- [ ] One wsjtx.exe at a time

**L3 Rig commands**
- [x] Dial frequency (checked; reported working with the FT-710)
- [x] Antenna tuner on/off (checked with Hamlib's dummy radio)
- [x] Antenna tuner tune cycle (checked with Hamlib's dummy radio)
- [x] Tune with a carrier, limited to 30 s by rig.exe (checked with Hamlib's dummy radio)
- [ ] Mode (FT4, FT2, FT8.......)
- [x] Tx power: the Pwr control sets the audio level at rig.exe (sent and accepted; the level was not measured)
- [ ] Split / separate transmit frequency (between 1500 and 2000 Hz, so radio filter does not cancel harmonics)

**L4 Status**
- [x] Radio online or not, with the reason (checked)
- [x] Dial frequency, PTT state, S-meter, power, SWR
- [x] Antenna tuner state and capabilities (checked with Hamlib's dummy radio)
- [ ] ALC
- [x] Mode of the radio (Data, USB etc.)
- [x] Transmit reports: started, completed, refused, ended early (checked); wsjtx shows refusals in the status bar (not checked)

**L6 Spectrum**
- [x] Receive audio from a sound card of the Radio PC (checked; reported working with the FT-710)
- [x] Waterfall rows to wsjtx (checked; reported working with the FT-710)
- [x] Signal meter level and peak (checked)
- [x] Rows left out on a slow link
- [ ] Yellow spectrum curve in "Cumulative" mode
- [ ] Row timing for modes other than FT8

**L1 Receive**
- [x] Decoder in rig.exe: FT8, three passes per slot, 200 to 4000 Hz (checked with a recording)
- [x] Decoded messages to wsjtx: Band Activity, Rx Frequency, ALL.TXT (checked with a recording; not yet with the FT-710)
- [ ] Modes other than FT8 (needs the mode from L3)
- [x] Decode range of the waterfall and decode depth of the Decode menu used by rig.exe (checked with a recording)
- [x] A-priori decoding with the calls and progress of the QSO, when "Enable AP" is on in wsjtx (switched on and decoding as before; no `a1` to `a7` decode seen, the recording has no signal weak enough)

**L5 Listening context**
- [x] Own call and grid, DX call and grid, QSO progress, receive and transmit offsets, decode range, depth and "Enable AP" to rig.exe, on every change and once per period (checked)

**L2 Send**
- [x] Encoder, modulator and slot timing in rig.exe: FT8 (checked with Hamlib's dummy radio; not yet on the air)
- [x] Keying the radio, with unkeying by rig.exe itself (checked with Hamlib's dummy radio)
- [x] Transmit audio to a sound card of the Radio PC (played without an error; not listened to or measured)
- [x] Stop / Halt Tx (checked)
- [x] A changed message replaces the one being sent (checked at rig.exe)
- [x] A request that comes too late in its slot is refused (checked)
- [ ] Modes other than FT8, Fox and SuperFox
- [x] High-SWR stop at the Radio PC: a message is ended above `SwrLimit` (2.5 unless set, as "Halt Tx when SWR > 2.5" of wsjtx; a tuning carrier is left alone) (checked with a made-up reading; Hamlib's dummy radio reports no SWR, so not yet with a real one)
- [x] Sub-band limit at the Radio PC: `TxRanges` in MHz, the amateur bands unless set (checked with Hamlib's dummy radio)
- [x] Transmit inhibit at the Radio PC: `TxInhibit=true`, `--inhibit-tx`, or the file `tx-inhibit` in the folder of rig.exe while it runs (checked)
- [x] wsjtx switches Enable Tx and Tune off and shows a warning when the protection acted (checked for Tune with the inhibit)
- [ ] The transmit inhibit of the WS fork (hold requests from a KEY agent over UDP)
- [ ] wsjtx ends its transmit display on the report of rig.exe (it now runs to the end of its own timing)

**Settings in wsjtx with the rig "Radio Node (rig.exe)"**
- [x] Sound card section greyed out (checked)
- [x] PTT, transmit audio source, mode, split and Hamlib update greyed out (checked)
- [x] "Read and display PWR and SWR" stays available: wsjtx shows the readings rig.exe sends, and rig.exe always takes them from the radio (built; not checked, Hamlib's dummy radio gives no readings)
- [x] "Halt Tx when SWR > 2.5" greyed out and not acted on: the high-SWR stop is rig.exe's (`SwrLimit`) (built; not checked)

**rig.exe**
- [x] Radio settings from a settings file of wsjtx (`--settings`) (checked)
- [x] Audio devices from the settings file or `--audio-in` / `--audio-out`, `--list-audio` (checked)
- [x] Mode of the radio from the settings file (`DataMode`: Data, USB or None), set when control of the radio is gained and with every frequency (checked with Hamlib's dummy radio)
- [x] Protection settings in the group `[RadioNode]` of the settings file: `SwrLimit`, `TxRanges`, `TxInhibit`; rig.exe does not start when one cannot be read (checked)
- [x] A recording in place of the audio input, for trying things out without a radio (`--audio-file`) (checked)
- [x] `deploy.bat` copies the programs and `rig-ft10.ini` to the other PC (checked to a local folder)

**Tests**
- [ ] The WS radio link test scripts