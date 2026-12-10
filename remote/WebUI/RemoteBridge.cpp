#include "RemoteBridge.hpp"

#include "remote/WebUI/RemoteProto.hpp"

#include <QWidget>
#include <QLineEdit>
#include <QSpinBox>
#include <QComboBox>
#include <QLabel>
#include <QProgressBar>
#include <QAbstractButton>
#include <QSlider>
#include <QAbstractSlider>
#include <QVector>
#include <QColor>
#include <QVariantMap>
#include <QMetaType>

// The waterfall colour table lives in the plotter translation unit; read it to
// stream the palette to browsers (so they colour the spectrum the same way).
extern QVector<QColor> g_ColorTbl;
#include <QTextEdit>
#include <QTextDocument>
#include <QTextBlock>
#include <QBrush>
#include <QApplication>
#include <QPixmap>
#include <QImage>
#include <QBuffer>
#include <QByteArray>
#include <QMouseEvent>
#include <QDateTimeEdit>
#include <QDateTime>
#include <QEvent>
#include <QJsonObject>
#include <QJsonDocument>
#include <QJsonArray>
#include <QGridLayout>
#include <QTimer>

RemoteBridge::RemoteBridge (QObject * uiRoot, RemoteProto * proto, QObject * parent)
  : QObject {parent}
  , m_proto {proto}
  , m_root {uiRoot}
{
  // Defer wiring until the event loop starts: some target widgets (status-bar
  // labels, progress bar) are created and given their objectName/parent later
  // in MainWindow's constructor, so findChild() must run after it completes.
  QTimer::singleShot (0, this, [this] { setupObservers (); });
}

void RemoteBridge::setupObservers ()
{
  // The Wide Graph is a separate top-level window; find both the plotter (streamed
  // as frames) and the dialog itself (root for its control-bar widgets). Done up
  // front so the reflect/drive helpers below can search it.
  for (QWidget * w : QApplication::allWidgets ())
    {
      if (w->objectName () == QLatin1String ("widePlot"))  m_waterfall = w;
      else if (w->objectName () == QLatin1String ("WideGraph")) m_wideGraph = w;
    }

  // Drive: a browser "click" command invokes the native button by objectName -
  // WSJT-X then runs its own real slot (Enable Tx / Halt Tx / Erase / ...). Controls
  // in the Wide Graph window aren't under m_root, so fall back to m_wideGraph.
  connect (m_proto, &RemoteProto::clickRequested, this, [this] (QString const& name) {
    QAbstractButton * b = m_root->findChild<QAbstractButton *> (name);
    if (!b && m_wideGraph) b = m_wideGraph->findChild<QAbstractButton *> (name);
    if (b) b->click ();
  });
  // Safety watchdog (SAF-1): the remote has been gone past the timeout -> disable
  // auto-transmit and halt any transmission, so the station never transmits unattended.
  connect (m_proto, &RemoteProto::haltTxRequested, this, [this] {
    if (auto * a = m_root->findChild<QAbstractButton *> (QStringLiteral ("autoButton")))
      if (a->isChecked ()) a->click ();     // turn Enable Tx off
    if (auto * s = m_root->findChild<QAbstractButton *> (QStringLiteral ("stopTxButton")))
      s->click ();                          // Halt Tx
  });
  // Waterfall Rx/Tx frequency selection: translate a click on the remote image
  // back to the native plotter (left = Rx, right = Tx) by posting a mouse event;
  // the plotter computes the frequency and WSJT-X updates Rx/Tx as for a real click.
  connect (m_proto, &RemoteProto::waterfallClickRequested, this,
           [this] (double xf, double yf, int button) {
    if (!m_waterfall) return;
    Qt::MouseButton const btn = (button == 2) ? Qt::RightButton : Qt::LeftButton;
    QPointF const pos (xf * m_waterfall->width (), yf * m_waterfall->height ());
    QMouseEvent press (QEvent::MouseButtonPress, pos, btn, btn, Qt::NoModifier);
    QApplication::sendEvent (m_waterfall, &press);
    QMouseEvent release (QEvent::MouseButtonRelease, pos, btn, Qt::NoButton, Qt::NoModifier);
    QApplication::sendEvent (m_waterfall, &release);
  });
  // Reflect checkable buttons/checkboxes so the remote shows their on/off state.
  // root is m_root (main window) or m_wideGraph (Wide Graph window).
  auto reflectButton = [this] (QObject * root, char const * name, char const * key) {
    if (!root) return;
    if (auto * b = root->findChild<QAbstractButton *> (QString::fromLatin1 (name)))
      {
        QString const k = QString::fromLatin1 (key);
        connect (b, &QAbstractButton::toggled, this,
                 [this, k] (bool on) { m_proto->publishField (k, on); });
        m_proto->publishField (k, b->isChecked ());
      }
  };
  reflectButton (m_root, "autoButton",       "tx_enabled");
  reflectButton (m_root, "monitorButton",    "monitoring");
  reflectButton (m_root, "txFirstCheckBox",  "tx_even");    // "Tx even/1st" checkbox
  reflectButton (m_root, "cbHoldTxFreq",     "hold_tx");    // "Hold Tx Freq" checkbox
  reflectButton (m_root, "cbAutoSeq",        "auto_seq");   // "Auto Seq" checkbox
  reflectButton (m_root, "cbCQonly",         "cq_only");    // control row checkboxes
  reflectButton (m_root, "cbBypass",         "bp");
  reflectButton (m_root, "cbMenus",          "menus");
  reflectButton (m_root, "DecodeButton",     "decoding");   // checkable buttons
  reflectButton (m_root, "tuneButton",       "tuning");
  reflectButton (m_root, "tunerButton",      "tuner_on");   // antenna tuner ON/OFF
  reflectButton (m_root, "houndButton",      "hound");
  reflectButton (m_wideGraph, "cbBars",      "wf_bars");    // Wide Graph control bar
  reflectButton (m_wideGraph, "cbFreq",      "wf_freq");
  reflectButton (m_wideGraph, "cbFlatten",   "wf_flatten");
  reflectButton (m_wideGraph, "cbRef",       "wf_ref");
  reflectButton (m_wideGraph, "cbControls",  "wf_controls"); // show/hide the control bar

  // Tx message "Next" selector: reflect which of the 6 radio buttons is checked.
  for (int n = 1; n <= 6; ++n)
    {
      auto * rb = m_root->findChild<QAbstractButton *> (QStringLiteral ("txrb%1").arg (n));
      if (!rb) continue;
      connect (rb, &QAbstractButton::toggled, this, [this, n] (bool on) {
        if (on) m_proto->publishField (QStringLiteral ("tx_next"), n);
      });
      if (rb->isChecked ()) m_proto->publishField (QStringLiteral ("tx_next"), n);
    }

  // Drive: a browser edited a text/combo widget -> push the value to the native
  // widget (search the main window first, then the Wide Graph window).
  connect (m_proto, &RemoteProto::setTextRequested, this,
           [this] (QString const& name, QString const& value) {
    auto apply = [&] (QObject * root) -> bool {
      if (!root) return false;
      if (auto * le = root->findChild<QLineEdit *> (name)) { le->setText (value); return true; }
      if (auto * cb = root->findChild<QComboBox *> (name)) { cb->setCurrentText (value); return true; }
      return false;
    };
    if (!apply (m_root)) apply (m_wideGraph);
  });
  // Drive: a browser changed a numeric widget (QSpinBox / QSlider).
  connect (m_proto, &RemoteProto::setValueRequested, this,
           [this] (QString const& name, int value) {
    auto apply = [&] (QObject * root) -> bool {
      if (!root) return false;
      if (auto * sb = root->findChild<QSpinBox *> (name)) { sb->setValue (value); return true; }
      if (auto * sl = root->findChild<QAbstractSlider *> (name)) { sl->setValue (value); return true; }
      return false;
    };
    if (!apply (m_root)) apply (m_wideGraph);
  });

  struct Spec { char const * name; char const * key; };

  // Value widgets: mirror live via the widget type's change signal; root is
  // m_root (main window) or m_wideGraph (Wide Graph window).
  auto reflectValue = [this] (QObject * root, char const * name, char const * key) {
    if (!root) return;
    auto * w = root->findChild<QObject *> (QString::fromLatin1 (name));
    if (!w) return;
    QString const k = QString::fromLatin1 (key);
    if (auto * le = qobject_cast<QLineEdit *> (w))
      connect (le, &QLineEdit::textChanged, this,
               [this, k] (QString const& t) { m_proto->publishField (k, t); });
    else if (auto * sb = qobject_cast<QSpinBox *> (w))
      connect (sb, static_cast<void (QSpinBox::*) (int)> (&QSpinBox::valueChanged), this,
               [this, k] (int v) { m_proto->publishField (k, v); });
    else if (auto * cb = qobject_cast<QComboBox *> (w))
      connect (cb, &QComboBox::currentTextChanged, this,
               [this, k] (QString const& t) { m_proto->publishField (k, t); });
    else if (auto * sl = qobject_cast<QAbstractSlider *> (w))
      connect (sl, &QAbstractSlider::valueChanged, this,
               [this, k] (int v) { m_proto->publishField (k, v); });
    publishCurrent (w, k);   // seed the initial value
  };

  static Spec const signalledMain[] = {
    {"dxCallEntry",   "dx_call"},
    {"dxGridEntry",   "dx_grid"},
    {"rptSpinBox",    "report"},
    {"TxFreqSpinBox", "tx_df"},
    {"RxFreqSpinBox", "rx_df"},
    {"tx1", "tx_msg_1"},   // Generate Std Msgs panel: the 6 Tx message slots
    {"tx2", "tx_msg_2"},   // (tx5 is a QComboBox, the rest QLineEdit)
    {"tx3", "tx_msg_3"},
    {"tx4", "tx_msg_4"},
    {"tx5", "tx_msg_5"},
    {"tx6", "tx_msg_6"},
    {"sbFtol", "f_tol"},     // TX panel: frequency tolerance (Hz)
    {"sbTR",   "tr_period"}, // T/R sequence length (s)
    {"respondComboBox", "cq_respond"}, // CQ auto-respond selector ("CQ: None" ...)
    {"bandComboBox",    "band"},       // band selector combo
    {"sbNB",            "nb"},         // noise blanker (%)
    {"outAttenuation",  "pwr"},        // Pwr slider
  };
  static Spec const signalledWide[] = {   // Wide Graph control bar
    {"bppSpinBox",          "wf_bpp"},
    {"fStartSpinBox",       "wf_start"},
    {"waterfallAvgSpinBox", "wf_navg"},
    {"paletteComboBox",     "wf_palette"},
    {"spec2dComboBox",      "wf_avgmode"},
    {"gainSlider",          "wf_gain"},
    {"gain2dSlider",        "wf_gain2d"},
    {"zeroSlider",          "wf_zero"},
    {"zero2dSlider",        "wf_zero2d"},
  };
  for (auto const& s : signalledMain) reflectValue (m_root, s.name, s.key);
  for (auto const& s : signalledWide) reflectValue (m_wideGraph, s.name, s.key);

  // T/R progress is a QProgressBar (has a change signal); publish as 0..100%.
  if (auto * pb = m_root->findChild<QProgressBar *> (QStringLiteral ("progressBar")))
    {
      auto const emitPct = [this, pb] {
        int const span = pb->maximum () - pb->minimum ();
        int const pct = span > 0 ? (pb->value () - pb->minimum ()) * 100 / span : 0;
        m_proto->publishField (QStringLiteral ("progress"), pct);
      };
      connect (pb, &QProgressBar::valueChanged, this, [emitPct] (int) { emitPct (); });
      emitPct ();
    }

  // Label-like widgets (and the meter) have no useful change signal; poll them.
  struct PolledSpec { char const * name; char const * key; char const * prop; };
  static PolledSpec const polled[] = {
    {"labDialFreq",         "dial_hz",   "text"},    // "14.074.000" -> Hz
    {"labAz",               "az",        "text"},
    {"tx_status_label",     "tx_status", "text"},     // "Receiving" / "Transmitting"
    {"last_tx_label",       "last_tx",   "text"},
    {"mode_label",          "mode",      "text"},
    {"ndecodes_label",      "ndecodes",  "text"},
    {"watchdog_label",      "watchdog",  "text"},
    {"signal_meter_widget", "rx_db",     "level"},    // SignalMeter::level (float)
    {"sbSubmode",           "submode",       "text"},    // "Submode A" -> "A"
    {"sbSubmode",           "submode_shown", "visible"},  // native hides it for FT8
    {"sbFtol",              "f_tol_shown",   "visible"},  // F Tol hidden for FT8
    {"sbTR",                "tr_shown",      "visible"},  // T/R hidden for FT8
    {"atuTuneButton",       "atu_tune_enabled",     "enabled"},  // enabled only if rig supports RIG_OP_TUNE
    {"tunerButton",         "tuner_switch_enabled", "enabled"},  // enabled only if rig supports RIG_FUNC_TUNER
    {"atuButton",           "atu_tuning",           "atuTuning"}, // tune cycle in progress (dynamic property)
  };
  for (auto const& s : polled)
    if (auto * w = m_root->findChild<QObject *> (QString::fromLatin1 (s.name)))
      m_polled.append ({w, QString::fromLatin1 (s.key), QString::fromLatin1 (s.prop), QString {}});
  if (!m_polled.isEmpty ())
    {
      m_pollTimer = new QTimer {this};
      m_pollTimer->setInterval (250);
      connect (m_pollTimer, &QTimer::timeout, this, [this] {
        for (auto & p : m_polled)
          {
            QVariant const v = p.w->property (p.prop.toUtf8 ().constData ());
            QString const cur = v.toString ();
            if (cur == p.last) continue;
            p.last = cur;
            if (p.key == QLatin1String ("dial_hz"))
              {
                QString digits;
                for (QChar const c : cur) if (c.isDigit ()) digits += c;
                if (!digits.isEmpty ()) m_proto->publishField (p.key, double (digits.toLongLong ()));
              }
            else if (p.key == QLatin1String ("rx_db"))
              m_proto->publishField (p.key, v.toDouble ());
            else if (p.key == QLatin1String ("submode"))
              {
                QString s = cur.trimmed ();
                if (s.startsWith (QLatin1String ("Submode"))) s = s.mid (7).trimmed ();
                m_proto->publishField (p.key, s);
              }
            else if (p.key.endsWith (QLatin1String ("_shown"))       // visibility flags
                     || p.key.endsWith (QLatin1String ("_enabled"))  // capability flags
                     || p.key == QLatin1String ("atu_tuning"))       // tune-in-progress flag
              m_proto->publishField (p.key, v.toBool ());
            else
              m_proto->publishField (p.key, cur);
          }

        // PWR/SWR/ALC box (native band_hopping_label, shown left of the T/R progress
        // bar when "PWR and SWR" is enabled). Re-find it every poll instead of caching
        // at startup: the native adds the widget lazily (on the first transmit), so a
        // cached lookup misses it whenever the setting wasn't already active. The value
        // comes from the rig via CAT, so it only fills in with a real rig while in Tx.
        {
          static QString lastText, lastShown, lastColor;
          auto * lbl = m_root->findChild<QLabel *> (QStringLiteral ("band_hopping_label"));
          QString const text = lbl ? lbl->text () : QString {};
          QString const shown = (lbl && lbl->isVisible ()) ? QStringLiteral ("1") : QStringLiteral ("0");
          QString const ss = lbl ? lbl->styleSheet () : QString {};
          QString color;
          if (ss.contains (QLatin1String ("#ff0000"))) color = QStringLiteral ("#ff0000");   // high SWR/ALC -> red
          else if (ss.contains (QLatin1String ("#ffff00"))) color = QStringLiteral ("#ffff00"); // warning -> yellow
          if (text  != lastText)  { lastText  = text;  m_proto->publishField (QStringLiteral ("pwr_swr"),       text); }
          if (shown != lastShown) { lastShown = shown; m_proto->publishField (QStringLiteral ("pwr_swr_shown"), shown == QLatin1String ("1")); }
          if (color != lastColor) { lastColor = color; m_proto->publishField (QStringLiteral ("pwr_swr_color"), color); }
        }

        // Band buttons: mirror the set the native UI currently shows. It follows
        // the operator's settings (VHF/UHF bands may be hidden) and the VHF/UHF
        // menu toggle switches the row; the active band is the one coloured
        // #00ff00 by check_button_color(). Publish the visible buttons in grid
        // order and resend only when the set/active band changes.
        QJsonArray bands;
        if (auto * lay = m_root->findChild<QGridLayout *> (QStringLiteral ("Band_buttons_Layout")))
          for (int i = 0; i < lay->count (); ++i)
            if (auto * b = qobject_cast<QAbstractButton *> (lay->itemAt (i)->widget ()))
              if (b->isVisible () && !b->text ().isEmpty ())
                {
                  int r, c, rs, cs; lay->getItemPosition (i, &r, &c, &rs, &cs);
                  QJsonObject o;
                  o["name"]   = b->objectName ();
                  o["label"]  = b->text ();
                  o["row"]    = r;
                  o["col"]    = c;
                  o["active"] = b->styleSheet ().contains (QLatin1String ("#00ff00"));
                  bands.append (o);
                }
        QString const sig = QString::fromUtf8 (QJsonDocument (bands).toJson (QJsonDocument::Compact));
        static QString lastBands;   // persists across polls (only one RemoteBridge)
        if (sig != lastBands) { lastBands = sig; m_proto->publishField (QStringLiteral ("bands"), bands); }
      });
      m_pollTimer->start ();
    }

  // Decode panes: observe the document's contentsChange, then emit whole new
  // blocks (coalesced so one line = one message, not per insert fragment).
  static char const * const panes[2] = {"decodedTextBrowser", "decodedTextBrowser2"};
  for (int i = 0; i < 2; ++i)
    {
      m_pane[i] = m_root->findChild<QTextEdit *> (QString::fromLatin1 (panes[i]));
      if (!m_pane[i]) continue;
      auto * doc = m_pane[i]->document ();
      m_paneLines[i] = doc->isEmpty () ? 0 : doc->blockCount ();
      connect (doc, &QTextDocument::contentsChange, this,
               [this] (int, int, int) { if (m_decodeTimer) m_decodeTimer->start (); });
    }
  m_decodeTimer = new QTimer {this};
  m_decodeTimer->setSingleShot (true);
  m_decodeTimer->setInterval (30);
  connect (m_decodeTimer, &QTimer::timeout, this, &RemoteBridge::flushDecodes);

  // Waterfall (Option 3): the plotter streams its per-line spectrum data directly
  // (crisp, full-resolution); we forward it to clients. A slow timer re-publishes the
  // colour palette (cheap) so palette changes reach the browser, backfilled on connect.
  if (m_waterfall)
    {
      // Queued: run the WebSocket send on the event loop, never synchronously inside
      // the plotter's real-time draw() path (doing so destabilised wsjtx.exe).
      qRegisterMetaType<QVariantMap> ("QVariantMap");
      connect (m_waterfall, SIGNAL (remoteSpectrum (QByteArray, QVariantMap)),
               this, SLOT (onRemoteSpectrum (QByteArray, QVariantMap)), Qt::QueuedConnection);
      auto const pushPalette = [this] {
        if (g_ColorTbl.isEmpty ()) return;
        QByteArray rgb;
        rgb.resize (256 * 3);
        for (int i = 0; i < 256; ++i)
          {
            QColor const c = g_ColorTbl[i % g_ColorTbl.size ()];
            rgb[i * 3 + 0] = char (c.red ());
            rgb[i * 3 + 1] = char (c.green ());
            rgb[i * 3 + 2] = char (c.blue ());
          }
        m_proto->publishPalette (rgb);
      };
      pushPalette ();                        // seed now so it is available for backfill
      m_wfTimer = new QTimer {this};
      m_wfTimer->setInterval (2000);
      connect (m_wfTimer, &QTimer::timeout, this, pushPalette);
      m_wfTimer->start ();
    }

  // Log QSO dialog: reflect it when it opens (Log QSO button or automatically),
  // and let the remote accept (with edits) or cancel it.
  for (QWidget * w : QApplication::allWidgets ())
    if (w->objectName () == QLatin1String ("LogQSO")) { m_logDlg = w; break; }
  if (m_logDlg)
    {
      m_logDlg->installEventFilter (this);
      connect (m_proto, &RemoteProto::qsoAcceptRequested, this, [this] (QString const& json) {
        applyQsoFields (json);
        QMetaObject::invokeMethod (m_logDlg, "accept");
      });
      connect (m_proto, &RemoteProto::qsoCancelRequested, this, [this] {
        QMetaObject::invokeMethod (m_logDlg, "reject");
      });
    }
}

bool RemoteBridge::eventFilter (QObject * obj, QEvent * event)
{
  if (obj == m_logDlg)
    {
      if (event->type () == QEvent::Show)      m_proto->publishQsoOpen (readQsoFields ());
      else if (event->type () == QEvent::Hide) m_proto->publishQsoClose ();
    }
  return QObject::eventFilter (obj, event);
}

QJsonObject RemoteBridge::readQsoFields () const
{
  QJsonObject f;
  if (!m_logDlg) return f;
  struct Fld { char const * name; char const * key; };
  static Fld const fields[] = {
    {"call","call"}, {"grid","grid"}, {"mode","mode"}, {"band","band"},
    {"sent","sent"}, {"rcvd","rcvd"}, {"name","name"}, {"comments","comments"},
    {"start_date_time","start"}, {"end_date_time","end"},
  };
  for (auto const& fd : fields)
    {
      auto * w = m_logDlg->findChild<QObject *> (QString::fromLatin1 (fd.name));
      if (!w) continue;
      QString v;
      if (auto * le = qobject_cast<QLineEdit *> (w))         v = le->text ();
      else if (auto * cb = qobject_cast<QComboBox *> (w))    v = cb->currentText ();
      else if (auto * dt = qobject_cast<QDateTimeEdit *> (w)) v = dt->dateTime ().toString ("yyyy-MM-dd hh:mm:ss");
      f[QString::fromLatin1 (fd.key)] = v;
    }
  return f;
}

void RemoteBridge::applyQsoFields (QString const& json)
{
  if (!m_logDlg) return;
  auto const obj = QJsonDocument::fromJson (json.toUtf8 ()).object ();
  struct Fld { char const * name; char const * key; };
  // Every field the native dialog lets the operator edit (all of them are plain
  // QLineEdit / QDateTimeEdit widgets - nothing is read-only on the desktop).
  static Fld const editable[] = {
    {"call","call"}, {"grid","grid"}, {"mode","mode"}, {"band","band"},
    {"sent","sent"}, {"rcvd","rcvd"}, {"name","name"}, {"comments","comments"},
    {"start_date_time","start"}, {"end_date_time","end"},
  };
  for (auto const& fd : editable)
    {
      QString const key = QString::fromLatin1 (fd.key);
      if (!obj.contains (key)) continue;
      QString const v = obj.value (key).toString ();
      auto * w = m_logDlg->findChild<QObject *> (QString::fromLatin1 (fd.name));
      if (auto * le = qobject_cast<QLineEdit *> (w))      le->setText (v);
      else if (auto * cb = qobject_cast<QComboBox *> (w)) cb->setCurrentText (v);
      else if (auto * dt = qobject_cast<QDateTimeEdit *> (w))
        {
          auto const t = QDateTime::fromString (v, "yyyy-MM-dd hh:mm:ss");
          if (t.isValid ()) dt->setDateTime (t);
        }
    }
}

void RemoteBridge::flushDecodes ()
{
  for (int i = 0; i < 2; ++i)
    {
      auto * te = m_pane[i];
      if (!te) continue;
      auto * doc = te->document ();
      int const cur = doc->isEmpty () ? 0 : doc->blockCount ();
      if (cur > m_paneLines[i])
        {
          for (int b = m_paneLines[i]; b < cur; ++b)
            {
              auto const block = doc->findBlockByNumber (b);
              auto const brush = block.blockFormat ().background ();
              QString const color = (brush.style () != Qt::NoBrush)
                                   ? brush.color ().name () : QString {};
              m_proto->publishDecode (i, block.text (), color);
            }
          m_paneLines[i] = cur;
        }
      else if (cur < m_paneLines[i])   // pane was cleared (Erase / band change)
        {
          m_proto->publishClear (i);
          m_paneLines[i] = cur;
        }
    }
}

void RemoteBridge::onRemoteSpectrum (QByteArray const& swide, QVariantMap const& meta)
{
  if (m_proto->hasClients ()) m_proto->publishSpectrum (swide, meta);
}

void RemoteBridge::publishCurrent (QObject * w, QString const& key)
{
  if (auto * le = qobject_cast<QLineEdit *> (w))       m_proto->publishField (key, le->text ());
  else if (auto * sb = qobject_cast<QSpinBox *> (w))   m_proto->publishField (key, sb->value ());
  else if (auto * cb = qobject_cast<QComboBox *> (w))  m_proto->publishField (key, cb->currentText ());
  else if (auto * sl = qobject_cast<QAbstractSlider *> (w)) m_proto->publishField (key, sl->value ());
}
