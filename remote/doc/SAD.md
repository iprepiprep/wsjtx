# Software Architecture: WSJT-X remote operation

> **Port status.** These documents were written for the WS fork (WSJT-X Improved 3.2.0), where the features below were first built. They are carried over here as the design for porting those features into this repository one step at a time. Ported so far, each behind a CMake option that is ON by default: the browser UI of SAD Part 1 (`FEATURE_REMOTE_WEB_UI`) and the first slice of the split of SAD Part 2, the dial frequency through `rig.exe` (`FEATURE_RADIO_LINK`). The antenna-tuner (ATU) control is ported as well, behind `FEATURE_AUTO_ATU`. Not ported: the ALC reading, which needs rig-control additions that exist only in the WS fork.

WSJT-X can be operated remotely in two ways. Both are kept so they can be evaluated side by side.

- **Part 1, Browser UI.** The complete WSJT-X runs on the PC at the radio and a browser page mirrors its Qt UI. It is built, behind the CMake option `FEATURE_REMOTE_WEB_UI`.
- **Part 2, Split.** The Qt UI and the QSO logic stay in `wsjtx.exe`, which runs on the operator's PC. Decoding, encoding, slot timing, keying and rig control move to a second program, `rig.exe`, on the PC at the radio. A first slice is built: the dial frequency (see "What is built" in Part 2).

## Part 1: Browser UI (WSJT-X Remote Web UI)

### Context
`wsjtx.exe` already owns the radio, audio, decoders, session state, and desktop UI. The remote UI is an **additional presentation** of that same running application — not a separate program and not a second engine.

### Principle
The remote interface is **in-process**: it observes the application's live state where that state already exists, and issues actions through the same paths the desktop UI uses. This keeps local and remote in lockstep and avoids duplicating the engine. The data a remote UI needs — spectrum, meters, decode panes, session state — lives inside the running application, so it is read there rather than reconstructed.

### Components
- **Station core** *(existing, unchanged)* — radio, audio, decoders, QSO/session state, desktop UI.
- **Remote interface** *(new, in-process)*
  - **Publisher** — observes state changes (decodes, status, spectrum, meters, TX messages, logged QSOs) and emits them.
  - **Command handler** — applies remote actions through the core's existing operations.
  - **Session server** — accepts browser connections, authenticates them, streams events, relays commands, and serves the web client.
- **Browser client** *(new)* — renders live state (waterfall, decode tables, status, controls) and sends operator actions.

### Data flow
```
state change     → Publisher       → Session server → Browser (render)
operator action  → Browser         → Session server → Command handler → Station core
```
- An inbound action produces a state change that flows back out, so core and browser stay in sync through one loop.
- On connect, the browser receives a full state snapshot, then incremental updates.

### Interfaces
- **Host ↔ browser** — one secure channel: a structured event/command stream, plus a compact binary stream for spectrum frames; served from the host.
- **Remote interface ↔ core** — internal: the publisher taps existing state-change points; the command handler calls existing operations.

### Concurrency
- Local and remote are peers on one shared session.
- Many may observe; exactly one holds control at a time; control can be handed over.

### Security
- Disabled by default; explicit opt-in to enable it and to expose it beyond the host.
- Encrypted transport, authenticated sessions.
- Commands accepted only from the authenticated controller; input validated before it reaches the core.

### Non-interference
- Runs alongside the core without touching timing-critical paths. Slow or absent clients never stall the application: state is sampled and coalesced, never blocking.

### Deployment
- One self-contained host application exposes both the desktop UI and the remote endpoint.
- The browser needs no install; the operator provides network reach (LAN/VPN).

## Part 2: Split (Qt UI on the Operator PC, radio work on the Radio PC)

### Context

Remote operation in Part 1 depends on a second UI. `wsjtx.exe` runs on the PC at the radio with its Qt UI, and a browser page (`remote/WebUI/remoteproto.html`) re-creates that UI by mirroring about 70 named widgets and redrawing the waterfall. Every UI feature has to be built twice, and [PROJECT_PLAN.md](PROJECT_PLAN.md) shows most of the second one still open.

The idea explored here makes the Qt UI itself usable remotely. The original program with its Qt UI runs on the PC where the operator sits. Only the work that must happen next to the radio moves to the PC at the radio: decoding, encoding, audio, slot timing, keying and Hamlib. The two halves talk over the internet through a small set of operations.

Each half is its own program. The one with the Qt UI keeps the name `wsjtx.exe`. The radio side is `rig.exe`.

The browser UI is kept as it is, so both ways of operating remotely can be evaluated side by side.

This part describes the concept: components, interfaces and rules of behaviour. Most of it is not built; "What is built" at the end lists the part that is. Code references name files and functions in this repository.

Terms used below:

- **Radio PC**: the PC wired to the radio. **Radio Node**: the half of WSJT-X that runs on it; its program is `rig.exe`.
- **Operator PC**: the PC away from the radio, where WSJT-X (`wsjtx.exe`) and its Qt UI run.
- **Complete WSJT-X**: both halves on one PC. Today that is the single program `wsjtx.exe`; open decision 5 covers what it becomes.
- **Slot**: one transmit/receive period (15 s in FT8).

### Two ways to operate remotely, both kept

```
A  Browser mirror: as today, kept

   Browser ~~~ [ complete WSJT-X: Qt UI + QSO logic + modem + keying + rig ] --- Radio
   anywhere                            Radio PC

B  Split: new

   [ WSJT-X: Qt UI + QSO logic ] ===== [ Radio Node: modem + keying + rig ] --- Radio
          Operator PC      internet              Radio PC

C  Split with a browser attached: follows from A and B

   Browser ~~~ [ WSJT-X: Qt UI + QSO logic ] ===== [ Radio Node ] --- Radio
   anywhere           Operator PC      internet   Radio PC

   ~~~ widget mirror (exists today)
   === Receive, Send, rig commands (the new cut)
   --- audio, CAT, PTT (unchanged)
```

The browser UI mirrors the Qt widgets, so it is served by whichever PC runs the Qt UI. In arrangement A that is the Radio PC, as today. In the split it comes along with WSJT-X to the Operator PC (arrangement C). The Radio Node alone cannot serve it, because the node has no Qt UI and no QSO logic to mirror.

In arrangement B audio never crosses the internet; messages do. One slot of decodes is a few kB, and the timing-critical work stays beside the radio.

### Architecture and interfaces (arrangement B, with the browser UI still available)

Marking: **[E]** existing, unchanged. **[M]** modified: exists inside today's program, changes form. **[N]** new.

```
    Operator        Browser UI       Station tools     Spot networks   Log services
  Qt desktop UI    phone, tablet JTAlert, GridTracker  PSK Reporter   N1MM, Cloudlog
        |                |                 |                 |               |
     U1 [E]           B1 [E]            O1 [E]            O2 [E]          O3 [E]
        |                |                 |                 |               |
+-------+----------------+-----------------+-----------------+---------------+-----+
| WSJT-X  wsjtx.exe  (the original program with its Qt UI)                    OPERATOR PC |
|                                                                                  |
|  Qt desktop UI [E]          QSO logic, auto-sequence [E] Log, worked-before [E]  |
|  unchanged                  Message generation [E]       Spot + log clients [E]  |
|                                                                                  |
|  Radio link client [N]   stands in for the local sound card, decoder and rig     |
|  Browser UI server [E]   unchanged; mirrors the Qt UI, runs wherever WSJT-X runs     |
+-------------------+--------------------------------------------------------------+
                    |
                    |   RADIO LINK   one secure connection over the internet
                    |
                    |   L1  Receive(decoded message) ............. to WSJT-X    [M]
                    |   L2  Send(message), Stop .................. to radio [N]
                    |   L3  Rig commands, e.g. Tune(type) ........ to radio [M]
                    |   L4  Status: rig, meters, sending ......... to WSJT-X    [M]
                    |   L5  Listening context .................... to radio [M]
                    |   L6  Spectrum for the waterfall ........... to WSJT-X    [M]
                    |   L7  Connect, authenticate, link watch .... both     [N]
                    |
+-------------------+--------------------------------------------------------------+
| RADIO NODE  rig.exe  (the radio-side half of WSJT-X, no operator UI)        RADIO PC |
|                                                                                  |
|  Link service [N]           Transmit sequencer [M]       Rig control [E]         |
|                             slot timing, keying          Hamlib                  |
|                                                                                  |
|  Encoder, modulator [E]     Decoder [E]                  Spectrum [M]            |
|  Radio + audio settings [M]                                                      |
+--------+---------------------+---------------------+-------------------+---------+
         |                     |                     |                   |
      R1 [E]                R2 [E]                R3 [E]              R4 [E]
        CAT                  Audio                  PTT                 Time
  Hamlib, serial          sound card          CAT / RTS / DTR        NTP / GPS
         |                     |                     |
+--------+---------------------+---------------------+--------+
|                            RADIO                            |
+-------------------------------------------------------------+
```

#### The radio link

L1 to L3 are the three core operations. L4 to L7 are additions; each is there for one reason, given below the table.

| ID | Operation | Direction | Carries | Status | Relation to today |
|----|-----------|-----------|---------|--------|-------------------|
| L1 | Receive(decoded message) | Radio PC to WSJT-X | one decoded message: slot, SNR, DT, offset, text; plus "pass finished" | Modified | the decoder's output lines, today read inside the program |
| L2 | Send(message), Stop | WSJT-X to Radio PC | message text, offset, slot. The Radio PC encodes it, waits for the slot, keys and transmits | New | today the transmit code reads the message straight from the UI fields |
| L3 | Rig commands | WSJT-X to Radio PC, on to Hamlib | Tune(type), set frequency, set mode, tuner on/off, power | Modified | today's in-program rig interface |
| L4 | Status | Radio PC to WSJT-X | actual frequency and mode, meters, tuner state, what is being sent | Modified | today's rig state updates and transmit indicators |
| L5 | Listening context | WSJT-X to Radio PC | own call, DX call, QSO progress, receive offset | Modified | today's decoder parameters |
| L6 | Spectrum | Radio PC to WSJT-X | waterfall rows | Modified | today's waterfall feed |
| L7 | Connection | both | connect, authenticate, link watch | New | none |

Why the four additions are needed:

- **L4 Status.** The Qt UI shows the dial frequency, the meters, the transmit indicator and the "Tx" lines. QSO progress and the log prompt are tied to a transmission actually happening. WSJT-X must hear all of that from the Radio PC.
- **L5 Listening context.** The decoder uses the own call, the DX call and the QSO progress to dig out weak replies (`MainWindow::decode()` in `widgets/mainwindow.cpp`). Without it the decoder is less sensitive than today.
- **L6 Spectrum.** The Qt waterfall is drawn from audio that the Operator PC no longer has.
- **L7 Connection.** A transmitter is reachable from the internet. The Radio PC must know who is connected and notice when the link is dead.

**Tune(type)** covers the two kinds WSJT-X has today. A tuning carrier is produced by the Radio PC's modulator and keying. An antenna-tuner cycle goes to the radio through Hamlib. WSJT-X sends the same command for both and the Radio PC routes it. Each is limited in time.

#### Other interfaces

| ID | Interface | Between | Status | Relation to today |
|----|-----------|---------|--------|-------------------|
| U1 | Qt desktop UI | operator, WSJT-X | Existing | unchanged |
| B1 | Browser UI | WSJT-X, browser | Existing | WebSocket 2240, HTTP 8080, `remote/WebUI/remoteproto.html`; unchanged, served by whichever PC runs the Qt UI |
| O1 | Application API | WSJT-X, station tools | Existing | UDP 2237 |
| O2 | Spot reporting | WSJT-X, spot networks | Existing | PSK Reporter, WSPRnet; in the split fed from L1 and L4 instead of local decoding |
| O3 | Log services and files | WSJT-X, services | Existing | N1MM, Cloudlog, eQSL, ADIF log, ALL.TXT |
| R1 | CAT | Radio Node, radio | Existing | Hamlib over serial/USB, including the ATU control |
| R2 | Audio | Radio Node, radio | Existing | sound card |
| R3 | PTT | Radio Node, radio | Existing | CAT, RTS or DTR |
| R4 | Time | time source, Radio PC | Existing | system clock; in the split only the Radio PC must be accurate |
| R5 | Decoder link (inside the node, not drawn) | modem parts | Existing | shared memory plus the `jt9` process |

### Rules of behaviour

1. **The Qt UI is complete on its own.** Remote operation through the split needs no second UI. The browser UI remains an option and keeps mirroring the Qt UI as before. The Radio Node has no operator interface.
2. **Slot timing and keying live at the radio.** The Radio PC's clock defines the slots. Every Receive and every Send names its slot. WSJT-X's own clock is used only for display.
3. **One Send, one transmission.** A Send asks for one transmission in one named slot. While Enable Tx is on, WSJT-X issues a Send for each transmit slot, as it selects a message for each period today. A second Send for the same slot replaces the first. Without a Send the Radio PC does not transmit, so a dead link stops transmissions by itself.
4. **WSJT-X believes the radio, not itself.** Frequency, mode, tuner state and "this message was sent in this slot" come back as Status. WSJT-X advances the QSO and offers the log entry on that report.
5. **Rig commands pass through.** WSJT-X says what it wants in on-air terms (dial frequency, mode, offset, power). How the Radio PC achieves it (transmit VFO shift, audio drive, PTT line, TX delay) stays there.
6. **Messages must arrive, display data may be dropped.** Receive, Send, rig commands and Status are small and are delivered in order. Spectrum and meters are thinned at the Radio PC when the link is slow.
7. **Protection stays at the radio.** The high-SWR stop, sub-band limits, the tune time limit and the TX inhibit act on the Radio PC whether or not the link is up. They are set in the group `[RadioNode]` of the settings file of rig.exe: `SwrLimit` (2.5 unless set, as "Halt Tx when SWR > 2.5" of wsjtx, 0 for none; it ends a message, not a tuning carrier), `TxRanges` (in MHz, the amateur bands unless set, `any` for no limit) and `TxInhibit`. The inhibit is also on while a file named `tx-inhibit` exists in the data folder of rig.exe, so that it can be switched at the Radio PC while rig.exe runs. (The TX inhibit of the WS fork, a hold asked for over UDP, is not part of this.)
8. **A closed, authenticated link.** Both ends prove who they are, the connection is encrypted, and the Radio PC accepts only the operations listed above.
9. **Same link near or far.** WSJT-X uses the same operations when both halves run on one PC. That is the complete WSJT-X of arrangement A, so today's station and its browser UI keep working.

### Timing in the split

```
  slot N (radio listens)                                      slot N+1 (radio transmits)
  |-[============ other stations transmit ============]-------|-[=== radio transmits ====
                                                 ^          ^   ^
                                                 D1         D2  TX
```

- **D1, about 11.8 s:** first decoder pass, on the part of the slot received so far.
- **D2, about 14.4 s:** final pass on the whole slot; it finds what D1 could not. A middle pass at 13.5 s only prepares for it and yields no decodes (the `nzhsym` 41 / 47 / 50 passes in `lib/ft8_decode.f90`).
- **TX, 15.5 s:** transmit audio starts 0.5 s into the next slot (`delay_ms` in `Modulator::start`, `Modulator/Modulator.cpp`).

After each pass the loop is: Receive goes to WSJT-X, the sequencer picks the next message, Send comes back.

| Mode | Slot | From decodes to transmit audio | Result |
|------|------|--------------------------------|--------|
| FT8, first pass | 15 s | 2.1 to 3.7 s | comfortable |
| FT8, final pass | 15 s | 1.1 s less the time the pass takes | a round trip up to about 300 ms behaves like today; about 1 s still works with a weaker signal |
| FT4 | 7.5 s | 1.75 s less the time the pass takes | fine up to about 300 ms |

A late Send is not fatal, and that is already true today. The program replaces the message after a transmission has begun, at the correct position in the slot and with no cutoff (`m_restart` in `MainWindow::guiUpdate`, `widgets/mainwindow.cpp`). Even on one PC the final pass often finishes after transmission has started. The split inherits this. Each 160 ms of delay costs one more of the signal's 79 symbols.

Not measured: how long a decoder pass takes on the Radio PC, and how many leading symbols can be lost before the partner fails to decode.

### Evaluating both

| | A: browser mirror | B: split |
|---|---|---|
| UI the operator uses | browser page | Qt UI |
| On the Radio PC | complete WSJT-X | Radio Node (`rig.exe`) |
| On the operator's device | a browser | WSJT-X (`wsjtx.exe`) |
| Crosses the internet | widget states, decode text, spectrum rows | Receive, Send, rig commands, status, spectrum |
| UI work per feature | twice: Qt UI and page | once |
| Effect of link delay | the display lags; QSO timing is unaffected, because the sequencer sits at the radio | the sequencer's round trip must fit before the next slot (see Timing) |
| Link lost | WSJT-X at the radio carries on; rule SAF-1 halts transmit after 2 minutes | no Send arrives, so transmissions stop after the current one |
| Station tools, log, reporting | on the Radio PC | on the Operator PC |
| Security of the link today | none: plain text, no authentication | to be built with the link (L7) |

### Who owns what in the split

| State | Owner | The other side |
|-------|-------|----------------|
| Actual frequency, mode, PTT, meters, tuner | Radio PC | WSJT-X shows it from Status |
| Slot clock | Radio PC | WSJT-X follows it |
| Rig model, serial port, sound card, levels, TX delay, per-band power memory | Radio PC | see open decision 1 |
| Decoder working memory (heard callsigns, averaging) | Radio PC | WSJT-X receives finished text |
| Own call, grid, DX call, QSO progress | WSJT-X | the Radio PC receives them as listening context |
| Message to send, offset, slot, Enable Tx | WSJT-X | the Radio PC receives one Send per transmission |
| QSO state, log, worked-before, reporting, colours, macros | WSJT-X | not visible |

### When things go wrong in the split

| Event | Radio PC | WSJT-X |
|-------|----------|----|
| Link lost while receiving | keeps receiving and decoding | shows the radio as offline; reconnects; continues with the next slot |
| Link lost while transmitting | finishes the current transmission; no further Send arrives, so it stays in receive | on reconnect reads from Status what was sent |
| Send arrives after its slot began | starts late at the correct position and reports it as late; refuses it once the slot is too far gone | the sequencer treats a refusal as a missed period |
| Radio PC clock is wrong | reports clock state in Status | warns the operator; decodes show a common time error |
| High SWR, tuner or rig fault | stops transmitting by itself; reports the cause | shows the alarm; turns Enable Tx off |
| Radio Node restarts | starts in receive; decoder memory is empty | recognises the restart; sends the listening context again |

### What fits the split

| Mode or feature | Fit |
|-----------------|-----|
| FT8, FT4 | fits as described |
| MSK144 and other fast modes | fits; decodes are delivered as they occur, and the message repeats within a transmission |
| Q65, JT65 | fits if averaging control and Doppler tracking become Radio PC functions |
| WSPR, FST4W | fits if the transmit schedule and band hopping run on the Radio PC |
| Fox, SuperFox | one transmission carries several messages built from a queue; Send must accept several messages, or that sequencer runs on the Radio PC |
| Echo | out of scope |

### Why the cut is realistic, and where the effort is

Today's program already contains each half of this cut in some form:

- The decoder is a separate process that receives a context snapshot and returns text lines. That is Receive plus listening context.
- Decodes forwarded from the companion wide-band program already drive the auto-sequencer, so a decode source outside the program is proven. This was observed in the WS fork and has not been checked in this repository.
- The rig interface already exchanges a whole state with a sequence number across a thread boundary. That is rig commands plus Status.
- The message can already change after transmission has begun.

The Qt UI stays as it is. The effort is in the code behind it, mostly on the transmit side: one periodic routine (`MainWindow::guiUpdate` in `widgets/mainwindow.cpp`) decides the slot, keys the radio, reads the message from the UI fields and updates QSO state in the same pass. Send is the operation that separates those, which is why it is the one new operation.

### Open decisions

Decided:

- The browser UI is kept, for evaluation alongside the split.
- The split is two programs. The one with the Qt UI keeps the name `wsjtx.exe`; the Radio Node is `rig.exe`.

Open:

1. **Radio and audio settings** (rig model, serial port, sound card, levels). Proposed: set on the Radio PC, since they describe hardware there. The alternative is editing them from the Qt Settings dialog over the link, which adds a settings operation.
2. **First modes.** Proposed: FT8 and FT4.
3. **How many WSJT-X at once.** Proposed: one WSJT-X connected to a Radio PC at a time.
4. **How the Radio PC is reached.** [URS.md](URS.md) assumes the operator provides a VPN. Direct exposure or a relay changes only L7.
5. **Both halves on one PC.** Arrangement A, and any station without a second PC, needs both halves on the Radio PC. Either `wsjtx.exe` keeps a built-in radio half for that case, or `wsjtx.exe` always talks to a `rig.exe`, which then runs beside it. Proposed: `wsjtx.exe` always talks to `rig.exe`, so there is one path to build and test. Until `rig.exe` is proven on air, `wsjtx.exe` keeps its present built-in radio half.

### Feasibility check

One measurement would confirm feasibility before anything is designed in detail: timestamp when decodes become available relative to the slot boundary on the running station (the `test/ws-dump.js` probe in the WS repository sees them as they appear), and compare that margin with the round-trip delay of the intended internet link.

### What is built

This slice was built first in the WS fork and is ported here behind the CMake option `FEATURE_RADIO_LINK`. The ALC reading is carried on the link but always reports its default here; the tuner state is real when `FEATURE_AUTO_ATU` is on.

A first slice exists: `wsjtx.exe` can use `rig.exe` as its radio for the dial frequency. The operator changes band or frequency in the Qt UI (or in the browser UI), `rig.exe` sets the radio, and the frequency the radio reports comes back and is what `wsjtx.exe` shows.

| Operation | Built |
|-----------|-------|
| L3 Rig commands | set frequency only |
| L4 Status | radio under control or the reason it is not, dial frequency, transmitting, meters, tuner state. Mode and clock state are not carried |
| L7 Connection | connect, a greeting that carries the protocol version, link watch (a probe every 5 s, the link counts as lost after 15 s without an answer, a new attempt every 2 s). No authentication and no encryption |
| L1 Receive, L2 Send, L5 Listening context, L6 Spectrum | not built |

How it is put together:

- **`rig.exe`** takes control of the radio with the same rig-control code as `wsjtx.exe` and listens for the radio link on TCP port 2242. It has no window; it reports what it does on its console. Sources: `remote/RadioLink/rig_main.cpp`, `remote/RadioLink/Node` (the radio side of the link operations) and `remote/RadioLink/Service` (the Link service).
- **Radio settings** are read by `rig.exe` on the Radio PC, as proposed in open decision 1. It reads them from the settings file of a `wsjtx.exe` set up on that PC, or from a file named on its command line; there is no settings operation on the link.
- **`wsjtx.exe`** offers the Radio Node as one more rig in its Settings: "Radio Node (rig.exe)", with the address of the Radio PC. Its built-in radio half is untouched, as open decision 5 proposes for now. Sources: `remote/RadioLink/RadioLinkTransceiver` and `remote/RadioLink/Client` (the Radio link client).
- **The link** is one WebSocket connection carrying one JSON object per message: `hello`, `status`, `setFrequency`, `error` (`remote/RadioLink/Wire.hpp`). The interfaces of all seven operations are declared in `remote/RadioLink/`; the ones not built do nothing yet.

Which source file is in which program is listed in `doc/SOURCE_MAP.md` of the WS repository, generated from the built programs by `source-map.bat`. At the time of writing `rig.exe` is made of 32 source files, 28 of them shared with `wsjtx.exe`. The decoder is in neither: it is the separate program `jt9.exe`, which `rig.exe` does not use yet.

Limits of this slice:

- `wsjtx.exe` cannot transmit through the Radio Node. A transmit request ends as a rig error, because keying belongs to the Send operation, which is not built.
- Audio is not part of it: `wsjtx.exe` still decodes from, and would transmit to, the sound card of its own PC.
- Rule 8 is not met. The link is plain and open to anyone who can reach the port, so it is for a trusted network only.
- `rig.exe` serves every connection; open decision 3 (one WSJT-X at a time) is not enforced.
- The radio's mode is left as it is, and split operation in `wsjtx.exe` must be set to "None".

Tests (in the WS repository): `test-riglink.bat` runs `test/riglink-freq.js` (the link against `rig.exe` alone) and `test/uitest-riglink.js` (browser UI, `wsjtx.exe`, `rig.exe` and a dummy radio end to end).
