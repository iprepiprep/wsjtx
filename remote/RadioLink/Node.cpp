#include "Node.hpp"

#include <exception>
#include <memory>

#include <QTimer>
#include <QDateTime>
#include <QFileInfo>
#include <QMetaObject>

#include "Receiver.hpp"
#include "Decoder.hpp"
#include "Transmitter.hpp"

#include "moc_Node.cpp"

namespace
{
  int const retry_interval_ms {5000}; // between attempts to take control of the radio

  // transmitting
  quint32 const tx_period_ms {15000}; // FT8, the only mode so far
  int const tx_delay_ms {200};        // from keying to audio, and from the end of the audio to unkeying, as in wsjtx.exe
  int const tx_too_early_ms {2000};   // a request for a slot further ahead than this is refused
  int const tx_audio_starts_ms {500}; // into the slot: where the signal of FT8 begins
  // into the slot: where the signal of FT8 ends (79 symbols of 0.16 s), with
  // a little to spare. The modulator does not say when a waveform
  // is through, so the end is timed, as wsjtx.exe does it.
  int const tx_message_end_ms {500 + 79 * 160 + 60};
  int const tx_carrier_limit_ms {30000};
  int const default_offset_hz {1500};
  int const max_offset_hz {5000};
  int const tx_width_hz {50};         // of an FT8 signal, upwards from its audio offset
  int const inhibit_interval_ms {1000};

  char const * outcome_text (RadioLink::TransmitOutcome outcome)
  {
    switch (outcome)
      {
      case RadioLink::TransmitOutcome::started: return "started";
      case RadioLink::TransmitOutcome::completed: return "completed";
      case RadioLink::TransmitOutcome::refused: return "refused";
      case RadioLink::TransmitOutcome::aborted: return "ended early";
      }
    return "";
  }

  QString one_line (QString text)
  {
    return text.replace ('\n', ' ').simplified ();
  }
}

namespace RadioLink
{
  Node::Node (TransceiverFactory * factory, TransceiverFactory::ParameterPack const& rig
              , Receiver * receiver, Decoder * decoder, Transmitter * transmitter, QObject * parent)
    : Link {parent}
    , factory_ {factory}
    , rigParameters_ (rig)
    , receiver_ {receiver}
    , decoder_ {receiver ? decoder : nullptr}
    , transmitter_ {transmitter}
    , tx_ {Tx::idle}
    , txKeyed_ {false}
    , txAudio_ {false}
    , txRun_ {-1}
    , lastOffsetHz_ {default_offset_hz}
    , txStartTimer_ {new QTimer {this}}
    , txLimitTimer_ {new QTimer {this}}
    , txTailTimer_ {new QTimer {this}}
    , rigMode_ {Transceiver::UNK}
    , inhibitTimer_ {new QTimer {this}}
    , inhibitSeen_ {false}
    , instance_ {static_cast<quint64> (QDateTime::currentMSecsSinceEpoch ())}
    , retryTimer_ {new QTimer {this}}
    , rig_ {nullptr}
    , wanted_ {false}
    , lastSequence_ {0}
  {
    retryTimer_->setSingleShot (true);
    retryTimer_->setInterval (retry_interval_ms);
    connect (retryTimer_, &QTimer::timeout, this, &Node::openRig);
    if (receiver_)
      {
        connect (receiver_, &Receiver::row, this, &Node::spectrum);
        connect (receiver_, &Receiver::note, this, &Node::note);
      }
    if (decoder_)
      {
        // in the same thread and at once: the decoder takes the audio
        // from the buffer the receiver has just filled
        connect (receiver_, &Receiver::row, decoder_, &Decoder::handleRow, Qt::DirectConnection);
        connect (decoder_, &Decoder::received, this, &Node::received);
        connect (decoder_, &Decoder::passFinished, this, &Node::passFinished);
        connect (decoder_, &Decoder::note, this, &Node::note);
      }
    inhibitTimer_->setInterval (inhibit_interval_ms);
    connect (inhibitTimer_, &QTimer::timeout, this, &Node::watchInhibit);
    txStartTimer_->setSingleShot (true);
    connect (txStartTimer_, &QTimer::timeout, this, &Node::proceed);
    txLimitTimer_->setSingleShot (true);
    connect (txLimitTimer_, &QTimer::timeout, this, [this] {
        if (Tx::carrier == tx_)
          {
            endTransmission (TransmitOutcome::aborted, TransmitCause::tuneTimeLimit);
          }
        else if (Tx::message == tx_)
          {
            endTransmission (TransmitOutcome::completed, TransmitCause::none);
          }
      });
    txTailTimer_->setSingleShot (true);
    txTailTimer_->setInterval (tx_delay_ms);
    connect (txTailTimer_, &QTimer::timeout, this, [this] {
        if (Tx::idle == tx_) key (false);
      });
    if (transmitter_)
      {
        connect (transmitter_, &Transmitter::note, this, &Node::note);
        connect (transmitter_, &Transmitter::ended, this, [this] (int run) {
            // the audio of the transmission in progress ended by itself
            if (Tx::idle != tx_ && txAudio_ && run == txRun_)
              {
                endTransmission (TransmitOutcome::completed, TransmitCause::none);
              }
          });
      }
    rigThread_.start ();
  }

  Node::~Node ()
  {
    wanted_ = false;
    retryTimer_->stop ();
    closeRig ();
    rigThread_.quit ();
    rigThread_.wait ();
  }

  void Node::open ()
  {
    wanted_ = true;

    // the Radio Node is its own end of the link, so it is connected at once
    ConnectionStatus connection;
    connection.state = ConnectionState::connected;
    connection.peer = "local";
    connection.nodeInstance = instance_;
    connection.roundTripMs = 0;
    Q_EMIT connectionChanged (connection);

    if (decoder_) decoder_->start ();
    if (receiver_) receiver_->start ();
    inhibitSeen_ = false;
    watchInhibit ();
    inhibitTimer_->start ();
    openRig ();
  }

  void Node::close ()
  {
    wanted_ = false;
    retryTimer_->stop ();
    inhibitTimer_->stop ();
    endTransmission (TransmitOutcome::aborted, TransmitCause::stopRequested);
    txTailTimer_->stop ();
    key (false);
    if (receiver_) receiver_->stop ();
    if (decoder_) decoder_->stop ();
    closeRig ();

    status_.rigOnline = false;
    status_.rigError.clear ();
    Q_EMIT statusChanged (status_);
    Q_EMIT connectionChanged (ConnectionStatus {});
  }

  void Node::openRig ()
  {
    if (!wanted_ || rig_) return;
    try
      {
        // as wsjtx.exe does for a local radio (Configuration::impl::open_rig):
        // rig control lives in a thread of its own and is reached with signals
        auto rig = factory_->create (rigParameters_, &rigThread_);
        rigConnections_ << connect (this, &Node::startRig, rig.get (), &Transceiver::start);
        rigConnections_ << connect (this, &Node::setRig, rig.get (), &Transceiver::set);
        rigConnections_ << connect (rig.get (), &Transceiver::update, this, &Node::handleRigUpdate);
        rigConnections_ << connect (rig.get (), &Transceiver::failure, this, &Node::handleRigFailure);

        rig_ = rig.release ();
        // it deletes itself once stopped, or when its thread ends
        connect (&rigThread_, &QThread::finished, rig_, &QObject::deleteLater);
        connect (rig_, &Transceiver::finished, rig_, &QObject::deleteLater, Qt::QueuedConnection);

        wanted_state_ = Transceiver::TransceiverState {};
        wanted_state_.mode (rigMode_);
        Q_EMIT startRig (lastSequence_);
      }
    catch (std::exception const& e)
      {
        handleRigFailure (QString::fromLocal8Bit (e.what ()));
      }
  }

  void Node::closeRig ()
  {
    if (!rig_) return;
    for (auto const& connection : rigConnections_)
      {
        disconnect (connection);
      }
    rigConnections_.clear ();

    // wait until rig control has let go of the radio
    QMetaObject::invokeMethod (rig_, "stop", Qt::BlockingQueuedConnection);
    rig_ = nullptr;
  }

  void Node::handleRigUpdate (Transceiver::TransceiverState const& state, unsigned sequenceNumber)
  {
    // Follow the radio, so that the next command does not undo what
    // was changed at the radio itself. The mode stays "unknown",
    // which leaves the mode of the radio alone.
    wanted_state_.online (state.online ());
    wanted_state_.frequency (state.frequency ());
#if defined (FEATURE_AUTO_ATU)
    wanted_state_.tuner (state.tuner ());
#endif

    auto const came_online = state.online () && !status_.rigOnline;

    status_.commandSequence = sequenceNumber;
    status_.rigOnline = state.online ();
    if (state.online ())
      {
        status_.rigError.clear ();
      }
    status_.dialFrequency = state.frequency ();
    status_.transmitting = state.ptt ();
    status_.signalLevel = state.level ();
    status_.powerMw = state.power ();
    status_.swrTimes100 = state.swr ();
#if defined (FEATURE_AUTO_ATU)
    status_.tunerOn = state.tuner ();
    status_.tunerTuning = state.atu_tuning ();
    status_.tunerTuneCapable = state.atu_tune_capable ();
    status_.tunerSwitchCapable = state.tuner_switch_capable ();
#endif
    // The ALC reading keeps its default: rig control here does not report it.

    if (came_online)
      {
        Q_EMIT note (QString {"radio online, dial %1 Hz"}.arg (status_.dialFrequency));
        if (Transceiver::UNK != rigMode_ && rig_)
          {
            // put the radio into its mode now, not only with the first command
            Q_EMIT setRig (wanted_state_, lastSequence_);
          }
      }
    Q_EMIT statusChanged (status_);

    // protection, on what the radio itself reports
    if (Tx::idle != tx_ && state.online ())
      {
        if (!inPermittedRange (state.frequency (), txReport_.offsetHz))
          {
            Q_EMIT note (QString {"protection: the radio is now at %1 Hz, outside the permitted ranges"}
                         .arg (state.frequency ()));
            endTransmission (TransmitOutcome::aborted, TransmitCause::subBandLimit);
          }
        else if (Tx::message == tx_ && txAudio_ && state.ptt ()
                 && protection_.swrLimitTimes100 && state.swr () > protection_.swrLimitTimes100)
          {
            Q_EMIT note (QString {"protection: SWR %1, above the limit of %2"}
                         .arg (state.swr () / 100., 0, 'f', 1).arg (protection_.swrLimitTimes100 / 100., 0, 'f', 1));
            endTransmission (TransmitOutcome::aborted, TransmitCause::highSwr);
          }
      }
  }

  void Node::handleRigFailure (QString const& reason)
  {
    Q_EMIT note ("no control of the radio: " + one_line (reason));
    endTransmission (TransmitOutcome::aborted, TransmitCause::rigFault);
    closeRig ();
    wanted_state_.ptt (false);

    status_.commandSequence = lastSequence_;
    status_.rigOnline = false;
    status_.rigError = reason;
    Q_EMIT statusChanged (status_);

    if (wanted_)
      {
        retryTimer_->start ();
      }
  }

  void Node::setFrequency (Radio::Frequency dialFrequency, unsigned sequenceNumber)
  {
    lastSequence_ = sequenceNumber;
    if (!rig_)
      {
        // No control of the radio. Answer all the same, so that the
        // sender sees its command was dealt with and what the state is.
        status_.commandSequence = sequenceNumber;
        Q_EMIT statusChanged (status_);
        return;
      }
    wanted_state_.online (true);
    wanted_state_.frequency (dialFrequency);
    Q_EMIT setRig (wanted_state_, sequenceNumber);
  }

  bool Node::answerWithoutRig (unsigned sequenceNumber)
  {
    lastSequence_ = sequenceNumber;
    if (rig_) return false;
    // No control of the radio. Answer all the same, so that the
    // sender sees its command was dealt with and what the state is.
    status_.commandSequence = sequenceNumber;
    Q_EMIT statusChanged (status_);
    return true;
  }

  void Node::tune (TuneType type, bool on, unsigned sequenceNumber)
  {
    if (TuneType::antennaTuner != type)
      {
        // a tuning carrier, made here by the transmitter
        lastSequence_ = sequenceNumber;
        if (!on)
          {
            if (Tx::carrier == tx_) endTransmission (TransmitOutcome::aborted, TransmitCause::stopRequested);
          }
        else if (Tx::carrier != tx_)
          {
            TransmitReport carrier;
            carrier.kind = TransmitKind::tuneCarrier;
            carrier.offsetHz = lastOffsetHz_;
            auto cause = TransmitCause::none;
            auto const why = cannotTransmit (carrier.offsetHz, &cause);
            if (!why.isEmpty ())
              {
                refuse (carrier, cause, why);
              }
            else
              {
                // a message that is being sent gives way
                endTransmission (TransmitOutcome::aborted, TransmitCause::stopRequested);
                txReport_ = carrier;
                tx_ = Tx::carrier;
                txAudio_ = false;
                status_.tuning = true;
                txStartTimer_->start (0);
                txLimitTimer_->start (tx_carrier_limit_ms);
              }
          }
        status_.commandSequence = sequenceNumber;
        Q_EMIT statusChanged (status_);
        return;
      }
    if (answerWithoutRig (sequenceNumber)) return;
    // as the ATU button of wsjtx.exe does for a local radio: rig
    // control starts a tune cycle when this goes from off to on
    wanted_state_.online (true);
    wanted_state_.tune (on);
    Q_EMIT setRig (wanted_state_, sequenceNumber);
  }

  void Node::setTuner (bool on, unsigned sequenceNumber)
  {
#if defined (FEATURE_AUTO_ATU)
    if (answerWithoutRig (sequenceNumber)) return;
    wanted_state_.online (true);
    wanted_state_.tuner (on);
    Q_EMIT setRig (wanted_state_, sequenceNumber);
#else
    Q_UNUSED (on);
    answerWithoutRig (sequenceNumber);
    notCarriedOut ("setTuner");
#endif
  }

  //
  // transmitting
  //
  QString Node::cannotTransmit (int offsetHz, TransmitCause * cause) const
  {
    *cause = TransmitCause::txInhibit;
    if (inhibited ()) return "the transmit inhibit is on";
    *cause = TransmitCause::rigFault;
    if (!transmitter_ || !transmitter_->hasDevice ()) return "there is no audio output";
    if (!rig_ || !status_.rigOnline) return "there is no control of the radio";
    *cause = TransmitCause::subBandLimit;
    if (!inPermittedRange (status_.dialFrequency, offsetHz))
      {
        return QString {"%1 Hz is outside the permitted ranges"}.arg (status_.dialFrequency + qMax (0, offsetHz));
      }
    *cause = TransmitCause::none;
    return QString {};
  }

  bool Node::inhibited () const
  {
    return protection_.inhibit
      || (!protection_.inhibitFile.isEmpty () && QFileInfo::exists (protection_.inhibitFile));
  }

  // The signal is taken to be above the dial frequency (upper
  // sideband), as wsjtx.exe sends every mode.
  bool Node::inPermittedRange (Radio::Frequency dialFrequency, int offsetHz) const
  {
    if (protection_.txRanges.isEmpty ()) return true;
    auto const low = dialFrequency + static_cast<Radio::Frequency> (qMax (0, offsetHz));
    auto const high = low + tx_width_hz;
    for (auto const& range : protection_.txRanges)
      {
        if (low >= range.first && high <= range.second) return true;
      }
    return false;
  }

  void Node::watchInhibit ()
  {
    auto const on = inhibited ();
    if (on != inhibitSeen_)
      {
        inhibitSeen_ = on;
        Q_EMIT note (on ? "protection: the transmit inhibit is on, nothing is transmitted"
                     : "protection: the transmit inhibit is off");
      }
    if (on) endTransmission (TransmitOutcome::aborted, TransmitCause::txInhibit);
  }

  void Node::refuse (TransmitReport report, TransmitCause cause, QString const& why)
  {
    report.outcome = TransmitOutcome::refused;
    report.cause = cause;
    Q_EMIT note (QString {"transmit: %1 refused: %2"}
                 .arg (TransmitKind::tuneCarrier == report.kind ? QString {"tuning carrier"} : '"' + report.text + '"', why));
    Q_EMIT transmitReport (report);
  }

  void Node::key (bool on)
  {
    if (on) txTailTimer_->stop ();
    if (on == wanted_state_.ptt ()) return;
    wanted_state_.ptt (on);
    if (!rig_) return;
    wanted_state_.online (true);
    Q_EMIT setRig (wanted_state_, lastSequence_);
  }

  void Node::send (SendRequest const& request)
  {
    TransmitReport wanted;
    wanted.kind = TransmitKind::message;
    wanted.slot = request.slot;
    wanted.text = request.text.trimmed ();
    wanted.offsetHz = request.offsetHz;

    auto cause = TransmitCause::none;
    auto const why = cannotTransmit (request.offsetHz, &cause);
    if (!why.isEmpty ())
      {
        refuse (wanted, cause, why);
        return;
      }
    auto const into_slot = QDateTime::currentMSecsSinceEpoch () - request.slot.startMs;
    if (!request.slot.isValid () || tx_period_ms != request.slot.periodMs)
      {
        refuse (wanted, TransmitCause::slotTooLate, "not a slot of FT8, the only mode that can be sent yet");
        return;
      }
    if (into_slot >= 3 * qint64 (tx_period_ms) / 4 || into_slot < -tx_too_early_ms)
      {
        refuse (wanted, TransmitCause::slotTooLate
                , QString {"the request came %1 s after the start of its slot"}.arg (into_slot / 1000., 0, 'f', 1));
        return;
      }
    if (wanted.text.isEmpty () || request.offsetHz < 0 || request.offsetHz > max_offset_hz)
      {
        refuse (wanted, TransmitCause::none, "no message, or an audio offset outside 0 to 5000 Hz");
        return;
      }

    // something else that is on the air gives way; a message for the
    // same slot is replaced where it is
    auto const replaces = Tx::message == tx_ && txReport_.slot == request.slot;
    if (!replaces) endTransmission (TransmitOutcome::aborted, TransmitCause::stopRequested);

    wanted.text = transmitter_->encode (wanted.text, request.offsetHz);
    lastOffsetHz_ = request.offsetHz;
    txReport_ = wanted;
    if (replaces)
      {
        if (txAudio_) report (TransmitOutcome::started, TransmitCause::none, true);
        return;
      }

    tx_ = Tx::message;
    txAudio_ = false;
    // key at the start of the slot, or now when it has begun
    txStartTimer_->start (int (qMax (qint64 (0), -into_slot)));
    txLimitTimer_->start (int (tx_message_end_ms - into_slot));
  }

  void Node::proceed ()
  {
    if (Tx::idle == tx_) return;
    if (!txKeyed_)
      {
        txKeyed_ = true;
        key (true);
        txStartTimer_->start (tx_delay_ms);
        return;
      }
    // the radio has had time to switch to transmit: start the audio
    txAudio_ = true;
    auto late = false;
    if (Tx::carrier == tx_)
      {
        txRun_ = transmitter_->carrier (txReport_.offsetHz);
      }
    else
      {
        late = QDateTime::currentMSecsSinceEpoch () - txReport_.slot.startMs > tx_audio_starts_ms + 100;
        txRun_ = transmitter_->play ();
        if (decoder_) decoder_->transmitted ();
      }
    report (TransmitOutcome::started, TransmitCause::none, late);
  }

  void Node::endTransmission (TransmitOutcome outcome, TransmitCause cause)
  {
    if (Tx::idle == tx_) return;
    txStartTimer_->stop ();
    txLimitTimer_->stop ();
    if (txAudio_ && transmitter_) transmitter_->halt ();
    auto const was_carrier = Tx::carrier == tx_;
    auto const keyed = txKeyed_;
    tx_ = Tx::idle;
    txKeyed_ = false;
    txAudio_ = false;
    txRun_ = -1;
    report (outcome, cause);
    if (keyed)
      {
        // let the audio that is still in the sound card out, then unkey
        txTailTimer_->start ();
      }
    if (was_carrier)
      {
        status_.tuning = false;
        Q_EMIT statusChanged (status_);
      }
  }

  void Node::report (TransmitOutcome outcome, TransmitCause cause, bool late)
  {
    auto result = txReport_;
    result.outcome = outcome;
    result.cause = cause;
    result.late = late;
    Q_EMIT note (QString {"transmit: %1 %2%3"}
                 .arg (TransmitKind::tuneCarrier == result.kind ? QString {"tuning carrier"} : '"' + result.text + '"')
                 .arg (outcome_text (outcome))
                 .arg (late ? " (late)" : ""));
    Q_EMIT transmitReport (result);
  }

  void Node::stop ()
  {
    endTransmission (TransmitOutcome::aborted, TransmitCause::stopRequested);
  }

  void Node::setTxAttenuation (qreal attenuationDb, unsigned sequenceNumber)
  {
    if (transmitter_) transmitter_->setAttenuation (attenuationDb);
    lastSequence_ = sequenceNumber;
    status_.commandSequence = sequenceNumber;
    Q_EMIT statusChanged (status_);
  }

  void Node::setListeningContext (ListeningContext const& context)
  {
    if (decoder_) decoder_->setContext (context);
  }

  //
  // operations that are not carried out yet
  //
  void Node::setMode (Modes::Mode, unsigned) {notCarriedOut ("setMode");}

  void Node::notCarriedOut (char const * operation)
  {
    Q_EMIT note (QString {"%1 is not carried out yet"}.arg (operation));
  }
}
