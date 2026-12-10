#include "RemoteProto.hpp"

#include <QWebSocketServer>
#include <QWebSocket>
#include <QAbstractSocket>
#include <QHostAddress>
#include <QTcpServer>
#include <QTcpSocket>
#include <QFile>
#include <QCoreApplication>
#include <QTimer>
#include <QByteArray>
#include <QJsonDocument>
#include <algorithm>
#include <QJsonObject>
#include <QString>
#include <QtGlobal>

RemoteProto::RemoteProto (quint16 port, QObject * parent)
  : QObject {parent}
  , m_server {new QWebSocketServer {QStringLiteral ("ws-remote-proto"),
                                    QWebSocketServer::NonSecureMode, this}}
{
  // Bind all interfaces so the remote UI is reachable from other hosts on the
  // LAN. NOTE: plaintext, no authentication - anyone who can reach this port can
  // control the station (incl. Enable Tx). Only expose on a trusted network.
  if (m_server->listen (QHostAddress::Any, port))
    {
      connect (m_server, &QWebSocketServer::newConnection,
               this, &RemoteProto::onNewConnection);
      qInfo () << "RemoteProto: listening on ws://0.0.0.0:" << port;
    }
  else
    {
      qWarning () << "RemoteProto: failed to listen on port" << port
                  << "-" << m_server->errorString ();
    }

  // Heartbeat: periodically ping clients and drop any that stop ponging, so a
  // broken connection is reaped in seconds instead of lingering until the TCP
  // timeout (~90s), which could crash the socket teardown.
  m_pingTimer = new QTimer {this};
  m_pingTimer->setInterval (5000);
  connect (m_pingTimer, &QTimer::timeout, this, &RemoteProto::onPing);
  m_pingTimer->start ();

  // Safety watchdog (SAF-1): once the last remote client drops, halt transmit after
  // 2 minutes unless a client reconnects first - never transmit unattended remotely.
  int const ms = qEnvironmentVariableIntValue ("WSJTX_REMOTE_TX_WATCHDOG_MS");
  if (ms > 0) m_txWatchdogMs = ms;   // override (tests use a short period)
  qInfo () << "RemoteProto: TX safety watchdog" << m_txWatchdogMs << "ms";
  m_txWatchdog = new QTimer {this};
  m_txWatchdog->setSingleShot (true);
  connect (m_txWatchdog, &QTimer::timeout, this, [this] {
    qInfo () << "RemoteProto: TX watchdog expired - halting transmit";
    emit haltTxRequested ();
  });

  // In-process HTTP server so a remote browser can load the UI straight from the
  // station: open http://<station>:8080/ and the page connects its WebSocket back
  // to that same host automatically (it derives the WSJT-X host from location.hostname).
  // Same posture as the WSJT-X server - all interfaces, plaintext, no auth; expose only
  // on a trusted network. Port via WSJTX_REMOTE_HTTP_PORT (default 8080). The page is
  // read from disk per request, so editing it and reloading needs no restart.
  int httpPort = qEnvironmentVariableIntValue ("WSJTX_REMOTE_HTTP_PORT");
  if (httpPort <= 0 || httpPort > 65535) httpPort = 8080;
  m_httpServer = new QTcpServer {this};
  if (m_httpServer->listen (QHostAddress::Any, static_cast<quint16> (httpPort)))
    {
      qInfo () << "RemoteProto: serving remote UI on http://0.0.0.0:" << httpPort << "/";
      connect (m_httpServer, &QTcpServer::newConnection, this, [this] {
        while (QTcpSocket * sock = m_httpServer->nextPendingConnection ())
          {
            connect (sock, &QTcpSocket::disconnected, sock, &QObject::deleteLater);
            connect (sock, &QTcpSocket::readyRead, this, [this, sock] { serveHttp (sock); });
          }
      });
    }
  else
    {
      qWarning () << "RemoteProto: HTTP listen failed on port" << httpPort << "-"
                  << m_httpServer->errorString () << "(UI still loadable via file://)";
    }
}

RemoteProto::~RemoteProto ()
{
  // m_clients are re-parented to this, so Qt's parent/child cleanup
  // deletes them; just stop accepting new connections.
  m_server->close ();
  if (m_httpServer) m_httpServer->close ();
}

void RemoteProto::serveHttp (QTcpSocket * sock)
{
  if (sock->property ("served").toBool ()) return;          // one response per connection
  QByteArray buf = sock->property ("httpbuf").toByteArray () + sock->readAll ();
  if (!buf.contains ("\r\n\r\n")) { sock->setProperty ("httpbuf", buf); return; }  // headers incomplete

  QByteArray const requestLine = buf.left (buf.indexOf ("\r\n"));
  QList<QByteArray> const parts = requestLine.split (' ');
  QByteArray const method = parts.value (0);
  QByteArray path = parts.value (1);
  int const q = path.indexOf ('?');
  if (q >= 0) path = path.left (q);

  int status = 404;
  QByteArray statusText = "Not Found";
  QByteArray contentType = "text/plain; charset=utf-8";
  QByteArray body = "Not found";
  if (method == "GET" && (path == "/" || path == "/index.html" || path == "/remoteproto.html"))
    {
      // WSJTX_REMOTE_HTML (if set) points at the page during development; otherwise
      // serve the copy deployed next to wsjtx.exe.
      QString htmlPath = QString::fromLocal8Bit (qgetenv ("WSJTX_REMOTE_HTML"));
      if (htmlPath.isEmpty () || !QFile::exists (htmlPath))
        htmlPath = QCoreApplication::applicationDirPath () + QStringLiteral ("/remoteproto.html");
      QFile f {htmlPath};
      if (f.open (QIODevice::ReadOnly))
        {
          body = f.readAll ();
          contentType = "text/html; charset=utf-8";
          status = 200; statusText = "OK";
        }
      else
        {
          status = 500; statusText = "Internal Server Error";
          body = "remoteproto.html not found (set WSJTX_REMOTE_HTML or deploy it beside wsjtx.exe)";
        }
    }

  QByteArray resp;
  resp += "HTTP/1.1 " + QByteArray::number (status) + ' ' + statusText + "\r\n";
  resp += "Content-Type: " + contentType + "\r\n";
  resp += "Content-Length: " + QByteArray::number (body.size ()) + "\r\n";
  resp += "Cache-Control: no-store\r\n";
  resp += "Connection: close\r\n\r\n";
  resp += body;
  sock->setProperty ("served", true);
  sock->write (resp);
  sock->flush ();
  sock->disconnectFromHost ();
}

void RemoteProto::onNewConnection ()
{
  while (m_server->hasPendingConnections ())
    {
      QWebSocket * client = m_server->nextPendingConnection ();
      // QWebSocketServer does not own the returned socket - adopt it so
      // it is cleaned up with this object and on disconnect.
      client->setParent (this);
      connect (client, &QWebSocket::disconnected,
               this, &RemoteProto::onDisconnected);
      connect (client, &QWebSocket::textMessageReceived,
               this, &RemoteProto::onTextMessage);
      connect (client, &QWebSocket::pong, this,
               [this] (quint64, QByteArray const&) {
                 m_awaitingPong.remove (qobject_cast<QWebSocket *> (sender ()));
               });
      m_clients.append (client);
      if (m_txWatchdog) m_txWatchdog->stop ();   // a remote is present again
      // Backfill the decode history so this client's panes match the desktop,
      // which shows every decode since start - not just ones after connect.
      for (auto const& d : m_decodeHistory)
        client->sendTextMessage (decodeJson (d.window, d.text, d.color));
      // Backfill the latest status fields (meta-object bridge values).
      if (!m_status.isEmpty ())
        {
          QJsonObject o;
          o["t"] = QStringLiteral ("status");
          for (auto it = m_status.cbegin (); it != m_status.cend (); ++it)
            o[it.key ()] = it.value ();
          client->sendTextMessage (QString::fromUtf8 (QJsonDocument (o).toJson (QJsonDocument::Compact)));
        }
      // Backfill an open Log QSO dialog so a late client still sees it.
      if (m_qsoOpen)
        {
          QJsonObject q;
          q["t"] = QStringLiteral ("qso");
          q["open"] = true;
          q["fields"] = m_qsoFields;
          client->sendTextMessage (QString::fromUtf8 (QJsonDocument (q).toJson (QJsonDocument::Compact)));
        }
      // Backfill the waterfall colour palette so the client can render immediately.
      if (!m_palette.isEmpty ())
        {
          QJsonObject p;
          p["t"] = QStringLiteral ("pal");
          p["rgb"] = QString::fromLatin1 (m_palette.toBase64 ());
          client->sendTextMessage (QString::fromUtf8 (QJsonDocument (p).toJson (QJsonDocument::Compact)));
        }
      emit clientConnected ();
    }
}

void RemoteProto::onDisconnected ()
{
  if (auto * client = qobject_cast<QWebSocket *> (sender ()))
    {
      m_awaitingPong.remove (client);
      m_clients.removeAll (client);
      client->deleteLater ();
      // Last remote gone -> arm the TX safety watchdog (SAF-1).
      if (m_txWatchdog && m_clients.isEmpty ())
        {
          m_txWatchdog->start (m_txWatchdogMs);
          qInfo () << "RemoteProto: last remote disconnected - TX watchdog armed"
                   << m_txWatchdogMs << "ms";
        }
    }
}

void RemoteProto::onPing ()
{
  // A client still in m_awaitingPong from the previous tick never answered the
  // last ping -> treat it as dead and drop it. Iterate a copy: abort() can
  // re-enter onDisconnected() and mutate m_clients mid-loop.
  for (QWebSocket * client : QList<QWebSocket *> (m_clients))
    {
      if (m_awaitingPong.contains (client))
        {
          m_awaitingPong.remove (client);
          client->abort ();   // forces disconnected() -> onDisconnected cleanup
        }
      else
        {
          m_awaitingPong.insert (client);
          client->ping ();
        }
    }
}

void RemoteProto::onTextMessage (QString const& text)
{
  auto const doc = QJsonDocument::fromJson (text.toUtf8 ());
  if (!doc.isObject ()) return;
  auto const o = doc.object ();
  auto const cmd = o.value (QStringLiteral ("cmd")).toString ();

  if (cmd == QLatin1String ("set_dial"))
    {
      // JSON numbers are doubles; a dial frequency in Hz is < 2^53 so the
      // round-trip is exact.
      auto const hz = static_cast<quint64> (o.value (QStringLiteral ("hz")).toDouble ());
      if (hz) emit setDialFrequencyRequested (hz);
    }
  else if (cmd == QLatin1String ("open_wav"))
    {
      auto const path = o.value (QStringLiteral ("path")).toString ();
      if (!path.isEmpty ()) emit openWavRequested (path);
    }
  else if (cmd == QLatin1String ("double_click"))
    {
      auto const text = o.value (QStringLiteral ("text")).toString ();
      auto const window = o.value (QStringLiteral ("window")).toInt ();
      auto const mods = static_cast<quint8> (o.value (QStringLiteral ("modifiers")).toInt ());
      if (!text.isEmpty ()) emit doubleClickRequested (text, window, mods);
    }
  else if (cmd == QLatin1String ("click"))
    {
      auto const name = o.value (QStringLiteral ("name")).toString ();
      if (!name.isEmpty ()) emit clickRequested (name);
    }
  else if (cmd == QLatin1String ("set_text"))
    {
      auto const name = o.value (QStringLiteral ("name")).toString ();
      if (!name.isEmpty ())
        emit setTextRequested (name, o.value (QStringLiteral ("value")).toString ());
    }
  else if (cmd == QLatin1String ("set_value"))
    {
      auto const name = o.value (QStringLiteral ("name")).toString ();
      if (!name.isEmpty ())
        emit setValueRequested (name, o.value (QStringLiteral ("value")).toInt ());
    }
  else if (cmd == QLatin1String ("wf_click"))
    {
      emit waterfallClickRequested (o.value (QStringLiteral ("x")).toDouble (),
                                    o.value (QStringLiteral ("y")).toDouble (),
                                    o.value (QStringLiteral ("button")).toInt ());
    }
  else if (cmd == QLatin1String ("qso_accept"))
    {
      auto const f = o.value (QStringLiteral ("fields")).toObject ();
      emit qsoAcceptRequested (QString::fromUtf8 (QJsonDocument (f).toJson (QJsonDocument::Compact)));
    }
  else if (cmd == QLatin1String ("qso_cancel"))
    {
      emit qsoCancelRequested ();
    }
}

void RemoteProto::sendAll (QString const& json)
{
  // Iterate a COPY of the client list: sending on a broken socket can emit
  // QWebSocket::disconnected() synchronously, and onDisconnected() then removes
  // it from m_clients. Iterating m_clients directly would invalidate this loop
  // mid-iteration (a silent crash seen ~1 min after a client drops). Also skip
  // sockets that are no longer connected.
  const auto clients = m_clients;
  for (QWebSocket * client : clients)
    {
      if (client->state () == QAbstractSocket::ConnectedState)
        client->sendTextMessage (json);
    }
}

QString RemoteProto::decodeJson (int window, QString const& text, QString const& color) const
{
  // Use QJsonDocument so the decode text (arbitrary characters) is escaped.
  QJsonObject o;
  o["t"] = QStringLiteral ("decode");
  o["window"] = window;
  o["text"] = text;
  if (!color.isEmpty ()) o["color"] = color;
  return QString::fromUtf8 (QJsonDocument (o).toJson (QJsonDocument::Compact));
}

void RemoteProto::publishDecode (int window, QString const& text, QString const& color)
{
  // Record every decode (even with no client connected) so a client that
  // connects later is backfilled with the same list the desktop shows.
  m_decodeHistory.append ({window, text, color});
  while (m_decodeHistory.size () > 1000) m_decodeHistory.removeFirst ();
  if (m_clients.isEmpty ()) return;
  sendAll (decodeJson (window, text, color));
}

void RemoteProto::publishClear (int window)
{
  // Drop this pane's history too, so a later client isn't backfilled with
  // lines the desktop has already cleared.
  m_decodeHistory.erase (std::remove_if (m_decodeHistory.begin (), m_decodeHistory.end (),
                                         [window] (DecodeLine const& d) { return d.window == window; }),
                         m_decodeHistory.end ());
  if (m_clients.isEmpty ()) return;
  sendAll (QStringLiteral ("{\"t\":\"clear\",\"window\":%1}").arg (window));
}

void RemoteProto::publishField (QString const& key, QJsonValue const& value)
{
  m_status.insert (key, value);   // remember for backfill on new connections
  if (m_clients.isEmpty ()) return;
  QJsonObject o;
  o["t"] = QStringLiteral ("status");
  o[key] = value;
  sendAll (QString::fromUtf8 (QJsonDocument (o).toJson (QJsonDocument::Compact)));
}

void RemoteProto::publishWaterfall (QString const& dataUri, double bwFraction)
{
  if (m_clients.isEmpty ()) return;   // transient frame; not backfilled
  QJsonObject o;
  o["t"] = QStringLiteral ("wf");
  o["img"] = dataUri;
  o["bw"] = bwFraction;
  sendAll (QString::fromUtf8 (QJsonDocument (o).toJson (QJsonDocument::Compact)));
}

void RemoteProto::publishSpectrum (QByteArray const& swide, QVariantMap const& meta)
{
  if (m_clients.isEmpty ()) return;   // transient line; not backfilled
  QJsonObject o = QJsonObject::fromVariantMap (meta);
  o["t"] = QStringLiteral ("spec");
  o["d"] = QString::fromLatin1 (swide.toBase64 ());
  sendAll (QString::fromUtf8 (QJsonDocument (o).toJson (QJsonDocument::Compact)));
}

void RemoteProto::publishPalette (QByteArray const& rgb)
{
  m_palette = rgb;   // remember so late-joining clients get the colours
  if (m_clients.isEmpty ()) return;
  QJsonObject o;
  o["t"] = QStringLiteral ("pal");
  o["rgb"] = QString::fromLatin1 (rgb.toBase64 ());
  sendAll (QString::fromUtf8 (QJsonDocument (o).toJson (QJsonDocument::Compact)));
}

void RemoteProto::publishQsoOpen (QJsonObject const& fields)
{
  m_qsoOpen = true;
  m_qsoFields = fields;
  if (m_clients.isEmpty ()) return;
  QJsonObject o;
  o["t"] = QStringLiteral ("qso");
  o["open"] = true;
  o["fields"] = fields;
  sendAll (QString::fromUtf8 (QJsonDocument (o).toJson (QJsonDocument::Compact)));
}

void RemoteProto::publishQsoClose ()
{
  m_qsoOpen = false;
  if (m_clients.isEmpty ()) return;
  sendAll (QStringLiteral ("{\"t\":\"qso\",\"open\":false}"));
}

