#include "Node.hpp"

#include <exception>
#include <memory>

#include <QTimer>
#include <QDateTime>
#include <QMetaObject>

#include "Receiver.hpp"
#include "Decoder.hpp"

#include "moc_Node.cpp"

namespace
{
  int const retry_interval_ms {5000}; // between attempts to take control of the radio

  QString one_line (QString text)
  {
    return text.replace ('\n', ' ').simplified ();
  }
}

namespace RadioLink
{
  Node::Node (TransceiverFactory * factory, TransceiverFactory::ParameterPack const& rig
              , Receiver * receiver, Decoder * decoder, QObject * parent)
    : Link {parent}
    , factory_ {factory}
    , rigParameters_ (rig)
    , receiver_ {receiver}
    , decoder_ {receiver ? decoder : nullptr}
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
    openRig ();
  }

  void Node::close ()
  {
    wanted_ = false;
    retryTimer_->stop ();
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
      }
    Q_EMIT statusChanged (status_);
  }

  void Node::handleRigFailure (QString const& reason)
  {
    Q_EMIT note ("no control of the radio: " + one_line (reason));
    closeRig ();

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
        // a tuning carrier needs the modulator and keying, which are not here yet
        answerWithoutRig (sequenceNumber);
        notCarriedOut ("tune with a carrier");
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
  // operations that are not carried out yet
  //
  void Node::send (SendRequest const&) {notCarriedOut ("send");}
  void Node::stop () {notCarriedOut ("stop");}
  void Node::setMode (Modes::Mode, unsigned) {notCarriedOut ("setMode");}
  void Node::setTxAttenuation (qreal, unsigned) {notCarriedOut ("setTxAttenuation");}
  void Node::setListeningContext (ListeningContext const&) {notCarriedOut ("setListeningContext");}

  void Node::notCarriedOut (char const * operation)
  {
    Q_EMIT note (QString {"%1 is not carried out yet"}.arg (operation));
  }
}
