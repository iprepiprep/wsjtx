#include "Service.hpp"

#include <QWebSocketServer>
#include <QWebSocket>
#include <QJsonObject>

#include "Wire.hpp"

#include "moc_Service.cpp"

namespace
{
  // unsent bytes on a connection above which spectrum rows are left out: about three rows
  qint64 const spectrum_backlog_limit {40000};
}

namespace RadioLink
{
  Service::Service (Link * node, quint64 nodeInstance, QObject * parent)
    : QObject {parent}
    , node_ {node}
    , nodeInstance_ {nodeInstance}
    , server_ {new QWebSocketServer {QStringLiteral ("ws-radio-link"), QWebSocketServer::NonSecureMode, this}}
    , sequence_ {0}
  {
    connect (server_, &QWebSocketServer::newConnection, this, &Service::handleNewConnection);
    connect (node_, &Link::statusChanged, this, &Service::handleStatus);
    connect (node_, &Link::spectrum, this, &Service::handleSpectrum);
    // decoded messages go to every connected wsjtx.exe, and are never left out
    connect (node_, &Link::received, this, [this] (DecodedMessage const& message) {
        sendToAll (Wire::toText (Wire::decoded (message)));
      });
    connect (node_, &Link::transmitReport, this, [this] (TransmitReport const& report) {
        sendToAll (Wire::toText (Wire::transmitReport (report)));
      });
    connect (node_, &Link::passFinished, this, [this] (DecodePassFinished const& pass) {
        sendToAll (Wire::toText (Wire::passFinished (pass)));
      });
  }

  Service::~Service ()
  {
  }

  bool Service::listen (QHostAddress const& address, quint16 port)
  {
    return server_->listen (address, port);
  }

  QString Service::errorString () const
  {
    return server_->errorString ();
  }

  void Service::handleNewConnection ()
  {
    while (auto * socket = server_->nextPendingConnection ())
      {
        socket->setParent (this); // the server does not own the sockets it hands out

        Peer peer;
        peer.name = socket->peerAddress ().toString () + ':' + QString::number (socket->peerPort ());
        peers_.insert (socket, peer);

        connect (socket, &QWebSocket::textMessageReceived, this, [this, socket] (QString const& text) {
            handleText (socket, text);
          });
        connect (socket, &QWebSocket::disconnected, this, [this, socket] {
            handleClosed (socket);
          });

        Q_EMIT note (peer.name + " connected");
        socket->sendTextMessage (Wire::toText (Wire::hello (nodeInstance_)));
        sendStatus (socket, peer);
      }
  }

  void Service::handleClosed (QWebSocket * socket)
  {
    auto const it = peers_.find (socket);
    if (it == peers_.end ()) return;
    Q_EMIT note (it->name + " disconnected");
    peers_.erase (it);
    socket->deleteLater ();
    if (peers_.isEmpty ())
      {
        // Nobody is left who could end a tuning carrier. A message
        // that is being sent runs to its end.
        node_->tune (TuneType::carrier, false, ++sequence_);
      }
  }

  void Service::handleText (QWebSocket * socket, QString const& text)
  {
    auto const it = peers_.find (socket);
    if (it == peers_.end ()) return;
    auto& peer = *it;

    QJsonObject message;
    if (!Wire::fromText (text, &message))
      {
        refuse (socket, peer, "a message must be one JSON object");
        return;
      }

    auto const op = Wire::operation (message);
    if (op == Wire::Op::setFrequency)
      {
        Radio::Frequency dial_frequency {0};
        unsigned peer_sequence {0};
        if (!Wire::toSetFrequency (message, &dial_frequency, &peer_sequence))
          {
            refuse (socket, peer, "setFrequency needs \"hz\" (a whole number above 0) and \"seq\" (a whole number)");
            return;
          }
        peer.pending.append (qMakePair (++sequence_, peer_sequence));
        Q_EMIT note (QString {"%1 setFrequency %2 Hz"}.arg (peer.name).arg (dial_frequency));
        node_->setFrequency (dial_frequency, sequence_);
      }
    else if (op == Wire::Op::tune)
      {
        TuneType type {TuneType::carrier};
        bool on {false};
        unsigned peer_sequence {0};
        if (!Wire::toTune (message, &type, &on, &peer_sequence))
          {
            refuse (socket, peer, "tune needs \"type\" (\"carrier\" or \"antennaTuner\"), \"on\" (true or false) and \"seq\" (a whole number)");
            return;
          }
        peer.pending.append (qMakePair (++sequence_, peer_sequence));
        Q_EMIT note (QString {"%1 tune %2 %3"}.arg (peer.name)
                     .arg (TuneType::antennaTuner == type ? "antennaTuner" : "carrier").arg (on ? "on" : "off"));
        node_->tune (type, on, sequence_);
      }
    else if (op == Wire::Op::setTuner)
      {
        bool on {false};
        unsigned peer_sequence {0};
        if (!Wire::toSetTuner (message, &on, &peer_sequence))
          {
            refuse (socket, peer, "setTuner needs \"on\" (true or false) and \"seq\" (a whole number)");
            return;
          }
        peer.pending.append (qMakePair (++sequence_, peer_sequence));
        Q_EMIT note (QString {"%1 setTuner %2"}.arg (peer.name).arg (on ? "on" : "off"));
        node_->setTuner (on, sequence_);
      }
    else if (op == Wire::Op::listeningContext)
      {
        ListeningContext context;
        if (!Wire::toListeningContext (message, &context))
          {
            refuse (socket, peer, "listeningContext needs \"myCall\", \"myGrid\", \"dxCall\", \"dxGrid\","
                    " \"qsoProgress\" (0 to 5), \"rxHz\", \"txHz\", \"lowHz\" below \"highHz\","
                    " \"depth\" (1 to 3) and \"ap\" (true or false)");
            return;
          }
        node_->setListeningContext (context);
      }
    else if (op == Wire::Op::setTxAttenuation)
      {
        qreal attenuation {0.};
        unsigned peer_sequence {0};
        if (!Wire::toSetTxAttenuation (message, &attenuation, &peer_sequence))
          {
            refuse (socket, peer, "setTxAttenuation needs \"db\" (0 or more) and \"seq\" (a whole number)");
            return;
          }
        peer.pending.append (qMakePair (++sequence_, peer_sequence));
        node_->setTxAttenuation (attenuation, sequence_);
      }
    else if (op == Wire::Op::send)
      {
        SendRequest request;
        if (!Wire::toSend (message, &request))
          {
            refuse (socket, peer, "send needs \"slotStartMs\", \"slotPeriodMs\", \"text\" and \"hz\" (a whole number)");
            return;
          }
        Q_EMIT note (QString {"%1 send \"%2\" at %3 Hz"}.arg (peer.name, request.text).arg (request.offsetHz));
        node_->send (request);
      }
    else if (op == Wire::Op::stop)
      {
        Q_EMIT note (peer.name + " stop");
        node_->stop ();
      }
    else
      {
        refuse (socket, peer, QString {"unknown operation \"%1\""}.arg (op));
      }
  }

  void Service::handleStatus (Status const& status)
  {
    status_ = status;
    for (auto it = peers_.begin (); it != peers_.end (); ++it)
      {
        // which of this peer's own commands does the status reflect?
        auto& peer = it.value ();
        while (!peer.pending.isEmpty () && peer.pending.first ().first <= status.commandSequence)
          {
            peer.reflected = peer.pending.takeFirst ().second;
          }
        sendStatus (it.key (), peer);
      }
  }

  void Service::handleSpectrum (SpectrumRow const& row)
  {
    if (peers_.isEmpty ()) return;
    auto const frame = Wire::spectrum (row);
    for (auto it = peers_.begin (); it != peers_.end (); ++it)
      {
        // Display data: on a slow link rows are left out instead of
        // queueing up behind each other (remote/doc/SAD.md Part 2, rule 6).
        if (it.key ()->bytesToWrite () < spectrum_backlog_limit)
          {
            it.key ()->sendBinaryMessage (frame);
          }
      }
  }

  void Service::sendToAll (QString const& text)
  {
    for (auto it = peers_.begin (); it != peers_.end (); ++it)
      {
        it.key ()->sendTextMessage (text);
      }
  }

  void Service::sendStatus (QWebSocket * socket, Peer const& peer)
  {
    auto status = status_;
    status.commandSequence = peer.reflected;
    socket->sendTextMessage (Wire::toText (Wire::status (status)));
  }

  void Service::refuse (QWebSocket * socket, Peer const& peer, QString const& why)
  {
    Q_EMIT note (peer.name + " refused: " + why);
    socket->sendTextMessage (Wire::toText (Wire::error (why)));
  }
}
