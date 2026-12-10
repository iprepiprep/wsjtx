#ifndef REMOTE_BRIDGE_HPP__
#define REMOTE_BRIDGE_HPP__

#include <QObject>
#include <QList>
#include <QString>
#include <QByteArray>
#include <QVariantMap>

class QTimer;
class QTextEdit;
class QWidget;
class QEvent;
class QJsonObject;
class RemoteProto;

//
// RemoteBridge - meta-object bridge for the remote UI.
//
// Finds the widgets of interest purely by objectName via Qt's meta-object
// system (QObject::findChild), observes them generically, and mirrors their
// values to RemoteProto. No per-call-site hooks in WSJT-X:
//   * value widgets (QLineEdit/QSpinBox/QComboBox) -> their change signal
//   * label widgets (QLabel, no change signal)      -> polled
//   * decode panes (QTextEdit)                      -> QTextDocument::contentsChange,
//                                                      then diff blocks for new lines
//
class RemoteBridge final
  : public QObject
{
  Q_OBJECT

public:
  RemoteBridge (QObject * uiRoot, RemoteProto * proto, QObject * parent = nullptr);

protected:
  bool eventFilter (QObject * obj, QEvent * event) override;   // watch the Log QSO dialog show/hide

private slots:
  // Forward one plotter spectrum line to connected browsers (Option 3 waterfall).
  void onRemoteSpectrum (QByteArray const& swide, QVariantMap const& meta);

private:
  void setupObservers ();                                  // wire up reflection (deferred)
  QJsonObject readQsoFields () const;                      // current Log QSO dialog contents
  void applyQsoFields (QString const& json);               // push edited fields back before accept
  void publishCurrent (QObject * w, QString const& key);   // read + send a value widget now
  void flushDecodes ();                                    // emit new pane lines

  RemoteProto * m_proto;
  QObject * m_root;
  QTimer * m_pollTimer {nullptr};
  QTimer * m_decodeTimer {nullptr};

  struct Polled { QObject * w; QString key; QString prop; QString last; };
  QList<Polled> m_polled;          // label-like widgets with no change signal

  QTextEdit * m_pane[2] {nullptr, nullptr};   // 0 = Band Activity, 1 = Rx Frequency
  int m_paneLines[2] {0, 0};                  // lines already mirrored per pane

  QWidget * m_waterfall {nullptr};            // Wide Graph plotter, streamed as JPEG frames
  QWidget * m_wideGraph {nullptr};            // the Wide Graph dialog (root for its controls)
  QTimer * m_wfTimer {nullptr};
  QWidget * m_logDlg {nullptr};               // native Log QSO dialog
};

#endif
