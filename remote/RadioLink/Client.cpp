#include "Client.hpp"

#include <exception>
#include <tuple>

#include <QWebSocket>
#include <QTimer>
#include <QUrl>
#include <QHostAddress>
#include <QJsonObject>
#include <QDebug>

#include "Wire.hpp"
#include "Network/NetworkServerLookup.hpp"

#include "moc_Client.cpp"

namespace
{
  int const retry_interval_ms {2000}; // between attempts to connect
  int const watch_interval_ms {5000}; // between pings of the link watch
  int const watch_limit_ms {15000};   // no answer for this long: the link is lost
}

namespace RadioLink
{
  Client::Client (QString const& address, QObject * parent)
    : Link {parent}
    , address_ {address}
    , socket_ {nullptr}
    , retryTimer_ {nullptr}
    , watchTimer_ {nullptr}
    , wanted_ {false}
  {
  }

  Client::~Client ()
  {
  }

  void Client::open ()
  {
    wanted_ = true;
    if (!socket_)
      {
        // made here, not in the constructor, so that they belong to
        // the thread the client was moved to
        socket_ = new QWebSocket {QString {}, QWebSocketProtocol::VersionLatest, this};
        connect (socket_, &QWebSocket::connected, this, &Client::handleSocketConnected);
        connect (socket_, &QWebSocket::disconnected, this, &Client::handleSocketClosed);
        connect (socket_, &QWebSocket::textMessageReceived, this, &Client::handleText);
        connect (socket_, &QWebSocket::binaryMessageReceived, this, [this] (QByteArray const& frame) {
            // the only binary frame is a row of spectrum data (L6)
            sinceAnswer_.restart ();
            SpectrumRow row;
            if (ConnectionState::connected == connection_.state && Wire::toSpectrum (frame, &row))
              {
                Q_EMIT spectrum (row);
              }
          });
        connect (socket_, &QWebSocket::pong, this, [this] (quint64 elapsed, QByteArray const&) {
            handlePong (elapsed);
          });

        retryTimer_ = new QTimer {this};
        retryTimer_->setSingleShot (true);
        retryTimer_->setInterval (retry_interval_ms);
        connect (retryTimer_, &QTimer::timeout, this, &Client::connectNow);

        watchTimer_ = new QTimer {this};
        watchTimer_->setInterval (watch_interval_ms);
        connect (watchTimer_, &QTimer::timeout, this, &Client::watch);
      }
    if (ConnectionState::disconnected == connection_.state && !retryTimer_->isActive ())
      {
        connectNow ();
      }
  }

  void Client::close ()
  {
    wanted_ = false;
    if (!socket_) return;
    retryTimer_->stop ();
    socket_->abort ();          // normally ends in handleSocketClosed()
    if (ConnectionState::disconnected != connection_.state) handleSocketClosed ();
  }

  void Client::connectNow ()
  {
    if (!wanted_) return;

    QHostAddress host;
    quint16 port {0};
    try
      {
        std::tie (host, port) = network_server_lookup (address_, Wire::defaultPort);
      }
    catch (std::exception const&)
      {
        change (ConnectionState::disconnected
                , tr ("The address \"%1\" given for the Radio Node cannot be used").arg (address_));
        retryTimer_->start ();
        return;
      }

    QUrl url;
    url.setScheme ("ws");
    url.setHost (host.toString ());
    url.setPort (port);
    target_ = url.host () + ':' + QString::number (port);
    change (ConnectionState::connecting);
    socket_->open (url);
  }

  void Client::handleSocketConnected ()
  {
    // still "connecting" for the user of the link: the Radio Node's
    // greeting decides whether the two ends can talk
    sinceAnswer_.start ();
    watchTimer_->start ();
  }

  void Client::handleSocketClosed ()
  {
    if (ConnectionState::disconnected == connection_.state && lostReason_.isEmpty ())
      {
        return;                 // already dealt with
      }
    watchTimer_->stop ();
    auto reason = lostReason_;
    lostReason_.clear ();
    if (reason.isEmpty () && wanted_)
      {
        reason = ConnectionState::connected == connection_.state
          ? tr ("The connection to the Radio Node at %1 was lost").arg (target_)
          : tr ("No Radio Node answers at %1").arg (target_);
      }
    change (ConnectionState::disconnected, reason);
    if (wanted_) retryTimer_->start ();
  }

  void Client::handleText (QString const& text)
  {
    sinceAnswer_.restart ();

    QJsonObject message;
    if (!Wire::fromText (text, &message)) return;
    auto const op = Wire::operation (message);

    if (op == Wire::Op::hello)
      {
        int protocol {0};
        quint64 instance {0};
        if (!Wire::toHello (message, &protocol, &instance))
          {
            lost (tr ("The Radio Node at %1 sent a greeting that cannot be read").arg (target_));
          }
        else if (Wire::protocolVersion != protocol)
          {
            lost (tr ("The Radio Node at %1 uses version %2 of the radio link, this program uses version %3")
                  .arg (target_).arg (protocol).arg (Wire::protocolVersion));
          }
        else
          {
            connection_.peer = target_;
            connection_.nodeInstance = instance;
            change (ConnectionState::connected);
            socket_->ping ();   // a first round trip time at once, not only at the next watch
          }
      }
    else if (ConnectionState::connected != connection_.state)
      {
        // nothing but the greeting counts before the link is connected
      }
    else if (op == Wire::Op::status)
      {
        Q_EMIT statusChanged (Wire::toStatus (message));
      }
    else if (op == Wire::Op::decoded)
      {
        DecodedMessage decoded;
        if (Wire::toDecoded (message, &decoded)) Q_EMIT received (decoded);
      }
    else if (op == Wire::Op::transmitReport)
      {
        TransmitReport report;
        if (Wire::toTransmitReport (message, &report)) Q_EMIT transmitReport (report);
      }
    else if (op == Wire::Op::passFinished)
      {
        DecodePassFinished pass;
        if (Wire::toPassFinished (message, &pass)) Q_EMIT passFinished (pass);
      }
    else if (op == Wire::Op::error)
      {
        qWarning () << "Radio Node at" << target_ << "refused a message:" << message.value ("text").toString ();
      }
  }

  void Client::handlePong (quint64 elapsedMs)
  {
    sinceAnswer_.restart ();
    auto const round_trip = static_cast<int> (elapsedMs);
    if (ConnectionState::connected == connection_.state && round_trip != connection_.roundTripMs)
      {
        connection_.roundTripMs = round_trip;
        Q_EMIT connectionChanged (connection_);
      }
  }

  void Client::watch ()
  {
    if (sinceAnswer_.elapsed () > watch_limit_ms)
      {
        lost (tr ("The Radio Node at %1 stopped answering").arg (target_));
      }
    else
      {
        socket_->ping ();
      }
  }

  void Client::lost (QString const& reason)
  {
    lostReason_ = reason;
    socket_->abort ();          // normally ends in handleSocketClosed()
    if (ConnectionState::disconnected != connection_.state) handleSocketClosed ();
  }

  void Client::change (ConnectionState state, QString const& reason)
  {
    connection_.state = state;
    connection_.reason = reason;
    if (ConnectionState::connected != state)
      {
        connection_.peer.clear ();
        connection_.roundTripMs = -1;
      }
    if (ConnectionState::disconnected == state)
      {
        connection_.nodeInstance = 0;
      }
    Q_EMIT connectionChanged (connection_);
  }

  void Client::setFrequency (Radio::Frequency dialFrequency, unsigned sequenceNumber)
  {
    if (ConnectionState::connected != connection_.state) return;
    socket_->sendTextMessage (Wire::toText (Wire::setFrequency (dialFrequency, sequenceNumber)));
  }

  void Client::tune (TuneType type, bool on, unsigned sequenceNumber)
  {
    if (ConnectionState::connected != connection_.state) return;
    socket_->sendTextMessage (Wire::toText (Wire::tune (type, on, sequenceNumber)));
  }

  void Client::setTuner (bool on, unsigned sequenceNumber)
  {
    if (ConnectionState::connected != connection_.state) return;
    socket_->sendTextMessage (Wire::toText (Wire::setTuner (on, sequenceNumber)));
  }

  //
  // operations that have no message yet (see Wire.hpp)
  //
  void Client::send (SendRequest const& request)
  {
    if (ConnectionState::connected != connection_.state) return;
    socket_->sendTextMessage (Wire::toText (Wire::send (request)));
  }

  void Client::stop ()
  {
    if (ConnectionState::connected != connection_.state) return;
    socket_->sendTextMessage (Wire::toText (Wire::stop ()));
  }

  void Client::setTxAttenuation (qreal attenuationDb, unsigned sequenceNumber)
  {
    if (ConnectionState::connected != connection_.state) return;
    socket_->sendTextMessage (Wire::toText (Wire::setTxAttenuation (attenuationDb, sequenceNumber)));
  }

  void Client::setMode (Modes::Mode, unsigned) {notCarried ("setMode");}

  void Client::setListeningContext (ListeningContext const& context)
  {
    if (ConnectionState::connected != connection_.state) return;
    socket_->sendTextMessage (Wire::toText (Wire::listeningContext (context)));
  }

  void Client::notCarried (char const * operation)
  {
    qWarning ("RadioLink::Client: %s() is not carried by the radio link yet", operation);
  }
}
