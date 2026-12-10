#ifndef REMOTE_PROTO_HPP__
#define REMOTE_PROTO_HPP__

#include <QObject>
#include <QList>
#include <QMap>
#include <QPair>
#include <QSet>
#include <QJsonValue>
#include <QJsonObject>
#include <QByteArray>
#include <QVariantMap>

class QWebSocket;
class QWebSocketServer;
class QTimer;
class QTcpServer;
class QTcpSocket;

//
// RemoteProto - minimal prototype in-process WebSocket server.
//
// Streams live receive telemetry (decode progress + Rx audio dB), the
// current dial frequency, and decoded lines (Band Activity / Rx Frequency
// panes) to browser clients, and accepts a small set of commands back
// (currently: set the dial frequency). Deliberately tiny: binds all interfaces,
// plaintext, no authentication. Runs on the GUI thread, so publish*() must
// be called from that thread and the command signals are delivered there.
//
class RemoteProto final
  : public QObject
{
  Q_OBJECT

public:
  explicit RemoteProto (quint16 port, QObject * parent = nullptr);
  ~RemoteProto () override;

  // Push one decoded line to a pane: window 0 = Band Activity, 1 = Rx Frequency.
  // color is the native row background (e.g. "#aabbcc"), empty for none.
  void publishDecode (int window, QString const& text, QString const& color = {});

  // Tell clients a pane's decodes were cleared (window 0 or 1).
  void publishClear (int window);

  // Publish one named status field; used by the meta-object bridge generically.
  // Latest value per key is remembered and replayed to clients that connect later.
  void publishField (QString const& key, QJsonValue const& value);

  // Push one waterfall frame (a data: image URI); bwFraction = Rx bandwidth as a
  // fraction of the plot width, for the remote frequency-selection box.
  void publishWaterfall (QString const& dataUri, double bwFraction);

  // Remote UI (Option 3): one line of spectrum data (int16 dB*10 per plot column)
  // with its render parameters in meta, and the colour palette (256 RGB triples) -
  // the browser renders the waterfall/spectrum itself at full resolution.
  void publishSpectrum (QByteArray const& swide, QVariantMap const& meta);
  void publishPalette (QByteArray const& rgb);

  // The native Log QSO dialog opened (fields = its current contents) or closed.
  void publishQsoOpen (QJsonObject const& fields);
  void publishQsoClose ();

  // True while at least one browser is connected (lets callers skip work).
  bool hasClients () const { return !m_clients.isEmpty (); }

signals:
  // A browser requested a QSY to this dial frequency (Hz).
  void setDialFrequencyRequested (quint64 hz);
  // A browser requested decoding of a local .wav file (for testing).
  void openWavRequested (QString const& path);
  // A browser double-clicked a decode: relay the clicked line, its source
  // window (0 = Band Activity, 1 = Rx Frequency) and keyboard modifiers.
  void doubleClickRequested (QString const& text, int window, quint8 modifiers);
  // A browser clicked a button, identified by the native widget objectName.
  void clickRequested (QString const& name);
  // A browser edited a text/combo widget (by objectName) - e.g. a Tx message.
  void setTextRequested (QString const& name, QString const& value);
  // A browser changed a numeric widget (QSpinBox / QSlider) by objectName.
  void setValueRequested (QString const& name, int value);
  // A browser clicked the waterfall at fractional (x,y); button 0 = left (Rx),
  // 2 = right (Tx). Relayed to the native plotter as a mouse event.
  void waterfallClickRequested (double x, double y, int button);
  // A browser accepted (with edited fields) or cancelled the Log QSO dialog.
  void qsoAcceptRequested (QString const& fieldsJson);
  void qsoCancelRequested ();
  // A browser connected; MainWindow uses this to push current state.
  void clientConnected ();
  // Safety (SAF-1): no remote client has been connected for the watchdog period -
  // halt transmit so the station never transmits unattended after a dropped remote.
  void haltTxRequested ();

private slots:
  void onNewConnection ();
  void onDisconnected ();
  void onTextMessage (QString const& text);
  void onPing ();   // heartbeat: ping clients, drop ones that stop ponging

private:
  void sendAll (QString const& json);
  QString decodeJson (int window, QString const& text, QString const& color) const;
  void serveHttp (QTcpSocket * sock);   // minimal HTTP: serve the remote UI page

  QWebSocketServer * m_server;
  QTcpServer * m_httpServer {nullptr};  // serves remoteproto.html over HTTP
  QList<QWebSocket *> m_clients;
  QTimer * m_pingTimer {nullptr};
  QSet<QWebSocket *> m_awaitingPong;   // pinged clients that haven't ponged yet
  QTimer * m_txWatchdog {nullptr};     // started when the last client drops; fires -> haltTxRequested
  int m_txWatchdogMs {120000};         // 2 minutes (overridable via WSJTX_REMOTE_TX_WATCHDOG_MS, for tests)
  struct DecodeLine { int window; QString text; QString color; };
  QList<DecodeLine> m_decodeHistory;            // replayed to new clients
  QMap<QString, QJsonValue> m_status;           // latest value per field, replayed to new clients
  bool m_qsoOpen {false};                       // Log QSO dialog currently open?
  QJsonObject m_qsoFields;                       // its fields, replayed to new clients
  QByteArray m_palette;                          // latest waterfall palette, replayed to new clients
};

#endif
