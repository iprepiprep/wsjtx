//
// State of the modem, for rig.exe.
//
// wsjtx.exe keeps these in widgets/mainwindow.cpp. In the split the
// modem (decoder, encoder, modulator) belongs to the Radio Node
// (remote/doc/SAD.md Part 2), so rig.exe has them too.
//
// Nothing in rig.exe fills or reads them yet. They are defined now
// because rig control for TCI radios (Transceiver/TCITransceiver.cpp),
// which carries the audio itself, refers to them, and rig.exe offers
// every kind of rig control that wsjtx.exe has.
//
#include <QObject>

#include "commons.h"
#include "widgets/itoneAndicw.h"

dec_data_t dec_data;                   // received audio and decoder parameters, shared with Fortran
int volatile itone[MAX_NUM_SYMBOLS];   // audio tones for all Tx symbols
int volatile icw[NUM_CW_SYMBOLS];      // dits for the CW ID
