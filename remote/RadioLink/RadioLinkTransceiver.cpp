#include "RadioLinkTransceiver.hpp"

#include <QThread>
#include <QMutexLocker>
#include <QDeadlineTimer>
#include <QMetaObject>

#include "remote/RadioLink/Client.hpp"
#include "remote/RadioLink/SpectrumFeed.hpp"

#include "moc_RadioLinkTransceiver.cpp"

namespace
{
  int const start_timeout_ms {10000}; // for the Radio Node's first answer

  QString offline_text (RadioLink::Status const& status)
  {
    auto text = RadioLinkTransceiver::tr ("The Radio Node has no control of the radio");
    if (!status.rigError.isEmpty ())
      {
        text += ":\n" + status.rigError;
      }
    return text;
  }
}

char const * const RadioLinkTransceiver::rig_name {"Radio Node (rig.exe)"};

void RadioLinkTransceiver::register_transceivers (logger_type * /*logger*/,
                                                  TransceiverFactory::Transceivers * registry,
                                                  unsigned id)
{
  (*registry)[rig_name] = TransceiverFactory::Capabilities {id, TransceiverFactory::Capabilities::network, true};
}

RadioLinkTransceiver::RadioLinkTransceiver (logger_type * logger, QString const& address, QObject * parent)
  : TransceiverBase {logger, parent}
  , address_ {address}
  , linkThread_ {nullptr}
  , link_ {nullptr}
  , started_ {false}
  , sequence_ {0}
  , haveStatus_ {false}
{
  // what the main window wants transmitted; queued into this thread
  auto * const feed = RadioLink::SpectrumFeed::instance ();
  connect (feed, &RadioLink::SpectrumFeed::send, this, &RadioLinkTransceiver::feedSend);
  connect (feed, &RadioLink::SpectrumFeed::tuneCarrier, this, &RadioLinkTransceiver::feedTuneCarrier);
  connect (feed, &RadioLink::SpectrumFeed::txAttenuation, this, &RadioLinkTransceiver::feedTxAttenuation);
  connect (feed, &RadioLink::SpectrumFeed::listeningContext, this, &RadioLinkTransceiver::feedListeningContext);
}

RadioLinkTransceiver::~RadioLinkTransceiver ()
{
  closeLink ();
}

int RadioLinkTransceiver::do_start ()
{
  CAT_TRACE ("starting, Radio Node at: " << address_);
  closeLink ();                 // a start without a stop before it

  RadioLink::registerMetaTypes ();
  {
    QMutexLocker lock {&mutex_};
    connection_ = RadioLink::ConnectionStatus {};
    status_ = RadioLink::Status {};
    haveStatus_ = false;
  }
  sequence_ = 0;

  linkThread_ = new QThread {this};
  link_ = new RadioLink::Client {address_}; // no parent: it moves to the link's thread
  link_->moveToThread (linkThread_);
  connect (linkThread_, &QThread::finished, link_, &QObject::deleteLater);

  // The first news is needed while this thread waits below, so all
  // news is first noted in the link's thread ...
  connect (link_, &RadioLink::Link::connectionChanged, this, [this] (RadioLink::ConnectionStatus const& connection) {
      QMutexLocker lock {&mutex_};
      connection_ = connection;
      if (RadioLink::ConnectionState::connected != connection.state)
        {
          haveStatus_ = false;
        }
      news_.wakeAll ();
    }, Qt::DirectConnection);
  connect (link_, &RadioLink::Link::statusChanged, this, [this] (RadioLink::Status const& status) {
      QMutexLocker lock {&mutex_};
      status_ = status;
      haveStatus_ = true;
      news_.wakeAll ();
    }, Qt::DirectConnection);
  // ... and then acted on in this thread.
  connect (link_, &RadioLink::Link::connectionChanged, this, &RadioLinkTransceiver::handleConnection, Qt::QueuedConnection);
  connect (link_, &RadioLink::Link::statusChanged, this, &RadioLinkTransceiver::handleStatus, Qt::QueuedConnection);
  // Waterfall data and decoded messages do not pass through rig
  // control: they go straight to where the main window picks them up.
  connect (link_, &RadioLink::Link::spectrum
           , RadioLink::SpectrumFeed::instance (), &RadioLink::SpectrumFeed::row);
  connect (link_, &RadioLink::Link::received
           , RadioLink::SpectrumFeed::instance (), &RadioLink::SpectrumFeed::received);
  connect (link_, &RadioLink::Link::passFinished
           , RadioLink::SpectrumFeed::instance (), &RadioLink::SpectrumFeed::passFinished);
  connect (link_, &RadioLink::Link::transmitReport
           , RadioLink::SpectrumFeed::instance (), &RadioLink::SpectrumFeed::transmitReport);

  linkThread_->start ();
  QMetaObject::invokeMethod (link_, "open", Qt::QueuedConnection);

  // Wait for the link to be connected and for a status in which the
  // Radio Node either has the radio or says why not. A status with
  // neither means the Radio Node is still taking control of the radio.
  RadioLink::Status status;
  {
    QMutexLocker lock {&mutex_};
    QDeadlineTimer deadline {start_timeout_ms};
    for (;;)
      {
        auto const answered = RadioLink::ConnectionState::connected == connection_.state && haveStatus_;
        if (answered && (status_.rigOnline || !status_.rigError.isEmpty ()))
          {
            break;
          }
        if (RadioLink::ConnectionState::disconnected == connection_.state && !connection_.reason.isEmpty ())
          {
            throw error {connection_.reason}; // the first attempt failed
          }
        if (!news_.wait (&mutex_, deadline))
          {
            if (answered)
              {
                break;          // connected, but still without the radio
              }
            throw error {tr ("The Radio Node at \"%1\" did not answer in time").arg (address_)};
          }
      }
    status = status_;
  }
  if (!status.rigOnline)
    {
      throw error {offline_text (status)};
    }

  started_ = true;
  apply (status);

  // the frequency resolution of the radio is not carried by the link
  // yet, 1 Hz is assumed
  return 0;
}

void RadioLinkTransceiver::do_stop ()
{
  CAT_TRACE ("stopping");
  closeLink ();
}

void RadioLinkTransceiver::closeLink ()
{
  started_ = false;
  if (!linkThread_) return;

  link_->disconnect (this);     // no more news wanted
  if (linkThread_->isRunning ())
    {
      QMetaObject::invokeMethod (link_, "close", Qt::BlockingQueuedConnection);
      linkThread_->quit ();
      linkThread_->wait ();     // the link object is deleted as its thread finishes
    }
  else
    {
      delete link_;
    }
  link_ = nullptr;
  delete linkThread_;
  linkThread_ = nullptr;
}

void RadioLinkTransceiver::do_frequency (Frequency f, MODE /*mode*/, bool /*no_ignore*/)
{
  CAT_TRACE (f);
  if (!link_) return;

  auto const sequence = ++sequence_;
  auto * const link = link_;
  QMetaObject::invokeMethod (link, [link, f, sequence] {link->setFrequency (f, sequence);}, Qt::QueuedConnection);

  // Shown at once. The Radio Node's answer to this command then
  // decides what is shown, see apply().
  update_rx_frequency (f);
}

void RadioLinkTransceiver::do_tx_frequency (Frequency /*tx*/, MODE /*mode*/, bool /*no_ignore*/)
{
  // How the transmit frequency is reached is the Radio Node's
  // business (remote/doc/SAD.md Part 2, rule 5), so there is no separate
  // transmit frequency to set from here.
  update_other_frequency (0);
  update_split (false);
}

void RadioLinkTransceiver::do_mode (MODE /*mode*/)
{
  // the mode of the radio is not carried by the link yet
}

void RadioLinkTransceiver::do_ptt (bool on)
{
  CAT_TRACE (on);
  // Keying belongs to the Radio Node: it keys for a send request or a
  // tuning carrier (see feedSend() and feedTuneCarrier()) and unkeys
  // by itself. Unkeying from here means: stop, whatever is on the air.
  if (!on && link_)
    {
      auto * const link = link_;
      QMetaObject::invokeMethod (link, [link] {link->stop ();}, Qt::QueuedConnection);
    }
  update_PTT (on);
}

void RadioLinkTransceiver::feedSend (RadioLink::SendRequest const& request)
{
  if (!link_ || !started_) return;
  auto * const link = link_;
  QMetaObject::invokeMethod (link, [link, request] {link->send (request);}, Qt::QueuedConnection);
}

void RadioLinkTransceiver::feedTuneCarrier (bool on)
{
  if (!link_ || !started_) return;
  auto const sequence = ++sequence_;
  auto * const link = link_;
  QMetaObject::invokeMethod (link, [link, on, sequence] {
      link->tune (RadioLink::TuneType::carrier, on, sequence);
    }, Qt::QueuedConnection);
}

void RadioLinkTransceiver::feedTxAttenuation (qreal attenuationDb)
{
  if (!link_ || !started_) return;
  auto const sequence = ++sequence_;
  auto * const link = link_;
  QMetaObject::invokeMethod (link, [link, attenuationDb, sequence] {
      link->setTxAttenuation (attenuationDb, sequence);
    }, Qt::QueuedConnection);
}

void RadioLinkTransceiver::feedListeningContext (RadioLink::ListeningContext const& context)
{
  if (!link_ || !started_) return;
  auto * const link = link_;
  QMetaObject::invokeMethod (link, [link, context] {
      link->setListeningContext (context);
    }, Qt::QueuedConnection);
}

void RadioLinkTransceiver::handleStatus (RadioLink::Status const&)
{
  if (!started_) return;

  // act on the latest status, which may be newer than the one this
  // call was queued for
  RadioLink::Status status;
  {
    QMutexLocker lock {&mutex_};
    if (!haveStatus_) return;
    status = status_;
  }
  if (!status.rigOnline)
    {
      offline (offline_text (status));
      return;
    }
  apply (status);
  update_complete ();
}

void RadioLinkTransceiver::handleConnection (RadioLink::ConnectionStatus const&)
{
  if (!started_) return;

  RadioLink::ConnectionStatus connection;
  {
    QMutexLocker lock {&mutex_};
    connection = connection_;
  }
  if (RadioLink::ConnectionState::connected != connection.state)
    {
      offline (connection.reason.isEmpty ()
               ? tr ("The connection to the Radio Node was lost")
               : connection.reason);
      return;
    }
#if defined (FEATURE_LINK_LATENCY)
  // the round trip the link watch measured, for the status bar
  update_link_latency (connection.roundTripMs);
  update_complete ();
#endif
}

void RadioLinkTransceiver::apply (RadioLink::Status const& status)
{
  // The frequency is only taken from a status that reflects our
  // latest command; an older one would make the display jump back.
  if (status.commandSequence == sequence_)
    {
      update_rx_frequency (status.dialFrequency);
    }
  // PTT is not taken from the status: wsjtx.exe follows its own
  // request (see do_ptt()), and the Radio Node keys a little later.
  update_level (status.signalLevel);
  // always passed on; whether they are shown is decided in the main
  // window ("Read and display PWR and SWR" in Settings)
  update_power (status.powerMw);
  update_swr (status.swrTimes100);
#if defined (FEATURE_AUTO_ATU)
  update_capabilities (status.tunerTuneCapable, status.tunerSwitchCapable);
  update_tuner (status.tunerOn);
  update_atu_tuning (status.tunerTuning);
#endif
  // The ALC reading is not passed on: rig control here has no place for it yet.
}

void RadioLinkTransceiver::do_tune (bool on)
{
  // What rig control does with this for a local radio: start a tune
  // cycle of the antenna tuner (the ATU button).
  CAT_TRACE (on);
  if (!link_) return;
  auto const sequence = ++sequence_;
  auto * const link = link_;
  QMetaObject::invokeMethod (link, [link, on, sequence] {
      link->tune (RadioLink::TuneType::antennaTuner, on, sequence);
    }, Qt::QueuedConnection);
}

#if defined (FEATURE_AUTO_ATU)
void RadioLinkTransceiver::do_set_tuner (bool on)
{
  CAT_TRACE (on);
  if (!link_) return;
  auto const sequence = ++sequence_;
  auto * const link = link_;
  QMetaObject::invokeMethod (link, [link, on, sequence] {link->setTuner (on, sequence);}, Qt::QueuedConnection);
}
#endif
