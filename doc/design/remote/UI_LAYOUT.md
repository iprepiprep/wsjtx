# UI Layout — WSJT-X Desktop (reference for the web UI)

The remote web UI mirrors this layout. Source: `widgets/mainwindow.ui`, `widgets/widegraph.ui`. The object names at the end were checked against those two files in this repository.

## Main window
Four stacked bands: **menu → twin decode panes → control cluster → status bar.**

```
┌───────────────────────────────────────────────────────────────────┐
│ File · Configurations · View · Filters · Mode · Decode · Save · …  │ menu
├──────────────────────────────┬────────────────────────────────────┤
│  Band Activity               │  Rx Frequency                      │ two decode
│  UTC  dB  DT  Freq  Dr       │  UTC  dB  DT  Freq  Dr             │ panes, drag-
│  …scrolling decodes…         │  …scrolling decodes…              │ gable ~50/50
├──────────────────────────────┴────────────────────────────────────┤
│ Band: 160 80 60 40 30 20 17 15 12 10 6 2 70   (2 rows HF / VHF)    │
│ [CQonly][BP] LogQSO Stop Monitor Erase ClrAvg Decode  EnableTx     │ action
│              HaltTx Tune [Menus]                                   │ strip
│ ┌band/mode┬ dial + QSO + clock ┬ Tx audio ┬ Tx msgs: tab 1│2│3 ┬P┐│
│ │band ▼ ? │  14.078 000 (big)  │ Tx __Hz  │ [Gen Std] Next Now │w││ control
│ │NB [S] H │ DXCall │ DXGrid     │ ▲FTol▼   │ tx1 …….. ( )[Tx1] │r││ cluster
│ │   FT8   │ Az 251  16553km    │ Rx __Hz  │ tx2 …….. ( )[Tx2] │ ││
│ │   FT4   │ Lookup Add Ignore  │ Report   │ tx3…tx6           │ ││
│ │   Q65…  │ 2015 Jun17 01:23:45│ T/R  Sub │ tx5 = combo▼      │ ││
│ └─────────┴────────────────────┴──────────┴────────────────────┴─┘│
├───────────────────────────────────────────────────────────────────┤
│ Receiving │ FT8 │ #dec │ last Tx msg… │ ▓▓▓ progress ▓▓▓ │ watchdog │ status
└───────────────────────────────────────────────────────────────────┘
```

## Waterfall (separate, resizable window)
```
┌──────────────────────────────────────────────────────────┐
│ [▸] waterfall + 2D spectrum plot  (fills, resizable)      │
├──────────────────────────────────────────────────────────┤
│ Bars Freq │ Bins/Px Split Time │ Start NAvg │ Palette ▼ │ │
│ Flatten Ref Spec▼ │ WFgain WFzero 2Dgain 2Dzero │ Spec% Smooth │ Callsigns │
└──────────────────────────────────────────────────────────┘
```

## Regions
- **Decode panes** — Band Activity (left) + Rx Frequency (right), each a title + column header (`UTC dB DT Freq Dr`) + scrolling list; divider is draggable.
- **Control cluster** — 5 side-by-side blocks:
  1. **band / mode** — band combo + rig-status "?", NB%, Rx signal meter, mode column (H FT8 FT4 MSK Q65 JT65 Echo).
  2. **dial + QSO + clock** — big dial frequency; DX Call / DX Grid; azimuth + distance; Lookup / Add / Ignore; big UTC clock.
  3. **Tx audio** — Tx even/1st; Tx Hz; ▲ F Tol ▼; Rx Hz; Report; T/R; Submode.
  4. **Tx messages** — tabs on the left edge: **1** generated (6 rows of `message │ Next-radio │ Tx-now button` + Generate Std Msgs), **2** Fox/DXpedition queue, **3** band-hopping schedule.
  5. **Pwr** — vertical Tx power slider.
- **Action strip** — one row: Log QSO · Stop · Monitor · Erase · Clear Avg · Decode · **Enable Tx** · **Halt Tx** · Tune (+ CQ-only, BP, Menus).
- **Band buttons** — 2-row grid above the action strip.
- **Status bar** — Tx status · [config] · mode · #decodes · last Tx msg │ progress bar · watchdog.

## Maps to project phases
- **Dashboard** → status bar + the two decode tables.
- **Waterfall** → the plot window.
- **Control** → Tx-message rows + action strip + QSO entry + band/mode.

## Key controls by region (object names)
- Decodes: `decodedTextBrowser`, `decodedTextBrowser2`
- Dial / clock: `labDialFreq`, `labUTC`
- Band / mode: `bandComboBox`, `readFreq`, `ft8Button`/`ft4Button`/`q65Button`/`msk144Button`/`jt65Button`/`houndButton`/`echoButton`, `signal_meter_widget`
- QSO entry: `dxCallEntry`, `dxGridEntry`, `rptSpinBox`, `RxFreqSpinBox`, `TxFreqSpinBox`, `sbFtol`, `sbTR`, `sbSubmode`, `lookupButton`/`addButton`/`ignoreButton`
- Tx messages: `tx1..tx6` (tx5 = combo), `txrb1..txrb6` (Next), `txb1..txb6` (Now), `genStdMsgsPushButton`
- Actions: `logQSOButton`, `stopButton`, `monitorButton`, `EraseButton`, `DecodeButton`, `autoButton` (Enable Tx), `stopTxButton` (Halt Tx), `tuneButton`, `txFirstCheckBox`, `cbHoldTxFreq`, `outAttenuation` (Pwr)
- Status bar: `tx_status_label`, `mode_label`, `ndecodes_label`, `last_tx_label`, `progressBar`, `watchdog_label`
- Waterfall: `widePlot`, `paletteComboBox`, `gainSlider`/`gain2dSlider`, `zeroSlider`/`zero2dSlider`, `bppSpinBox`, `fStartSpinBox`, `fSplitSpinBox`, `spec2dComboBox`, `waterfallAvgSpinBox`, `cbFlatten`/`cbRef`
