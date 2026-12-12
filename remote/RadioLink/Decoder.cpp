#include "Decoder.hpp"

#include <cstring>
#include <cstddef>

#include <QCoreApplication>
#include <QProcess>
#include <QProcessEnvironment>
#include <QTimer>
#include <QThread>
#include <QDateTime>
#include <QStringList>

#include "commons.h"
#include "Radio.hpp"

#include "moc_Decoder.cpp"

extern dec_data_t dec_data;     // filled by RadioLink::Receiver

namespace
{
  // The values wsjtx.exe uses for FT8 (MainWindow::dataSink () and decode ()).
  int const samples_per_symbol {6912};
  int const early_pass {41};            // half-symbols into the slot
  int const early_pass_2 {47};
  int const last_pass {50};
  int const hung_check {40};            // a pass still running here is given up
  int const low_hz {200};
  int const high_hz {4000};
  int const max_hz {5000};          // the audio goes no higher

  int const restart_interval_ms {5000}; // before jt9 is started again after it ended

  void put (char * field, std::size_t size, QByteArray const& text)
  {
    // Fortran character fields: padded with spaces, no terminator
    std::memset (field, ' ', size);
    std::memcpy (field, text.constData (), qMin (size, std::size_t (text.size ())));
  }
}

namespace RadioLink
{
  Decoder::Decoder (QString const& instanceName, QDir const& dataDir, QDir const& tempDir, QObject * parent)
    : QObject {parent}
    , key_ {instanceName}
    , dataDir_ {dataDir}
    , tempDir_ {tempDir}
    , process_ {new QProcess {this}}
    , restartTimer_ {new QTimer {this}}
    , wanted_ {false}
    , busy_ {false}
    , passHalfSymbol_ {0}
    , decodedInSlot_ {0}
    , lastTransmitMs_ {0}
  {
    connect (process_, &QProcess::readyReadStandardOutput, this, &Decoder::readOutput);
    connect (process_, static_cast<void (QProcess::*) (int, QProcess::ExitStatus)> (&QProcess::finished)
             , this, [this] (int, QProcess::ExitStatus) {handleFinished ();});
    connect (process_, &QProcess::errorOccurred, this, [this] (QProcess::ProcessError error) {
        if (QProcess::FailedToStart == error)
          {
            Q_EMIT note ("decoder: cannot start " + process_->program () + ": " + process_->errorString ());
            handleFinished ();
          }
      });

    restartTimer_->setSingleShot (true);
    restartTimer_->setInterval (restart_interval_ms);
    connect (restartTimer_, &QTimer::timeout, this, &Decoder::launch);
  }

  Decoder::~Decoder ()
  {
    stop ();
  }

  void Decoder::start ()
  {
    if (wanted_) return;
    wanted_ = true;
    launch ();
  }

  void Decoder::stop ()
  {
    wanted_ = false;
    restartTimer_->stop ();
    busy_ = false;
    if (QProcess::NotRunning != process_->state ())
      {
        // as wsjtx.exe: 999 asks jt9 to end, which it sees between passes
        setIpc (-1, 999, -1);
        if (!process_->waitForFinished (2000))
          {
            process_->kill ();
            process_->waitForFinished (2000);
          }
      }
    if (memory_.isAttached ()) memory_.detach ();
  }

  bool Decoder::prepareMemory ()
  {
    if (memory_.isAttached ()) return true;
    memory_.setKey (key_);

    // Shared memory that is already there belongs to a jt9 left over
    // from a rig.exe that did not end in an orderly way: ask it to end
    // (as main () of wsjtx.exe does).
    for (int i = 0; i < 3 && memory_.attach (); ++i)
      {
        auto * dd = reinterpret_cast<dec_data_t *> (memory_.data ());
        memory_.lock ();
        dd->ipc[1] = 999;
        memory_.unlock ();
        memory_.detach ();
        QThread::sleep (1);
      }
    if (!memory_.create (sizeof (dec_data_t)))
      {
        Q_EMIT note ("decoder: no shared memory \"" + key_ + "\": " + memory_.errorString ());
        return false;
      }
    memory_.lock ();
    std::memset (memory_.data (), 0, sizeof (dec_data_t));
    memory_.unlock ();
    return true;
  }

  void Decoder::launch ()
  {
    if (!wanted_ || QProcess::NotRunning != process_->state ()) return;
    if (!prepareMemory () || !dataDir_.mkpath (".") || !tempDir_.mkpath ("."))
      {
        if (memory_.isAttached ())
          {
            Q_EMIT note ("decoder: cannot make " + QDir::toNativeSeparators (dataDir_.absolutePath ())
                         + " or " + QDir::toNativeSeparators (tempDir_.absolutePath ()));
          }
        restartTimer_->start ();
        return;
      }
    setIpc (0, 0, 0);
    busy_ = false;

    // as wsjtx.exe starts it (MainWindow::MainWindow ())
    auto const app_dir = QCoreApplication::applicationDirPath ();
    QStringList const arguments {
      "-s", key_
      , "-w", "1"
      , "-m", QString::number (qMin (qMax (QThread::idealThreadCount () - 1, 1), 3))
      , "-e", QDir::toNativeSeparators (app_dir)
      , "-a", QDir::toNativeSeparators (dataDir_.absolutePath ())
      , "-t", QDir::toNativeSeparators (tempDir_.absolutePath ())
      , "-r", QDir::toNativeSeparators (app_dir)
      };
    auto environment = QProcessEnvironment::systemEnvironment ();
    environment.insert ("OMP_STACKSIZE", "10M");
    process_->setProcessEnvironment (environment);
    process_->start (QDir::toNativeSeparators (app_dir) + QDir::separator () + "jt9", arguments
                     , QIODevice::ReadWrite | QIODevice::Unbuffered);
    Q_EMIT note ("decoder: FT8, " + QString::number (low_hz) + " to " + QString::number (high_hz) + " Hz");
  }

  void Decoder::handleFinished ()
  {
    busy_ = false;
    if (!wanted_ || restartTimer_->isActive ()) return;
    Q_EMIT note ("decoder: jt9 is not running, nothing is decoded. Trying again in a few seconds.");
    restartTimer_->start ();
  }

  void Decoder::setIpc (int halfSymbol, int start, int done)
  {
    auto * dd = reinterpret_cast<dec_data_t *> (memory_.data ());
    if (!dd) return;
    memory_.lock ();
    if (halfSymbol >= 0) dd->ipc[0] = halfSymbol;
    if (start >= 0) dd->ipc[1] = start;
    if (done >= 0) dd->ipc[2] = done;
    memory_.unlock ();
  }

  void Decoder::handleRow (SpectrumRow const& row)
  {
    if (!wanted_ || QProcess::Running != process_->state ()) return;

    setIpc (row.halfSymbol, -1, -1); // lets jt9 see how far the slot is
    if (hung_check == row.halfSymbol && busy_)
      {
        Q_EMIT note ("decoder: the last pass did not finish, giving it up");
        endPass ();
      }
    if (early_pass == row.halfSymbol || early_pass_2 == row.halfSymbol || last_pass == row.halfSymbol)
      {
        startPass (row.slot, row.halfSymbol);
      }
  }

  void Decoder::setContext (ListeningContext const& context)
  {
    auto wanted = context;
    wanted.decodeHighHz = qMin (wanted.decodeHighHz, max_hz);
    if (wanted.decodeLowHz < 0 || wanted.decodeHighHz > max_hz || wanted.decodeLowHz >= wanted.decodeHighHz)
      {
        wanted.decodeLowHz = low_hz;
        wanted.decodeHighHz = high_hz;
      }
    wanted.decodeDepth = qBound (1, wanted.decodeDepth, 3);

    // said in the log when something other than the state of the QSO changes
    auto was = context_;
    was.qsoProgress = wanted.qsoProgress;
    if (was != wanted)
      {
        Q_EMIT note (QString {"decoder: %1 to %2 Hz, depth %3, a-priori decoding %4, own call %5, DX call %6, receiving at %7 Hz, transmitting at %8 Hz"}
                     .arg (wanted.decodeLowHz).arg (wanted.decodeHighHz).arg (wanted.decodeDepth)
                     .arg (wanted.aPriori ? "on" : "off")
                     .arg (wanted.myCall.isEmpty () ? QString {"not set"} : wanted.myCall)
                     .arg (wanted.dxCall.isEmpty () ? QString {"none"} : wanted.dxCall)
                     .arg (wanted.rxOffsetHz).arg (wanted.txOffsetHz));
      }
    context_ = wanted;
  }

  void Decoder::transmitted ()
  {
    lastTransmitMs_ = QDateTime::currentMSecsSinceEpoch ();
  }

  void Decoder::startPass (Slot const& slot, int halfSymbol)
  {
    if (busy_) return;          // the pass before still runs: this one is left out
    if (slot.startMs != passSlot_.startMs) decodedInSlot_ = 0;
    passSlot_ = slot;
    passHalfSymbol_ = halfSymbol;

    auto const slot_start = QDateTime::fromMSecsSinceEpoch (slot.startMs, Qt::UTC);
    auto const time = slot_start.time ();

    // What MainWindow::dataSink () and decode () of wsjtx.exe set for
    // FT8 with a local radio, with fixed values where wsjtx.exe takes
    // them from its window. The other members stay 0.
    auto& p = dec_data.params;
    p.nutc = time.hour () * 10000 + time.minute () * 100 + time.second ();
    p.ndiskdat = false;
    p.ntrperiod = int (slot.periodMs / 1000);
    p.nQSOProgress = static_cast<int> (context_.qsoProgress);
    p.nfqso = context_.rxOffsetHz;
    p.nftx = context_.txOffsetHz;
    p.newdat = true;
    p.npts8 = (halfSymbol * samples_per_symbol) / 16;
    p.nfa = context_.decodeLowHz;
    p.nfSplit = 2700;
    p.nfb = context_.decodeHighHz;
    p.ntol = 20;
    p.nzhsym = halfSymbol;
    p.nsubmode = 0;
    p.nagain = false;
    p.nagainfil = false;
    p.ndepth = context_.decodeDepth;
    p.lft8apon = context_.aPriori;
    // as wsjtx.exe: only CQ messages unless a message was sent in the last 5 minutes
    p.lapcqonly = !lastTransmitMs_ || QDateTime::currentMSecsSinceEpoch () - lastTransmitMs_ > 300 * 1000;
    p.ljt65apon = false;
    p.napwid = 50;
    p.ntxmode = 8;
    p.nmode = 8;
    p.minw = 0;
    p.nclearave = false;
    p.minSync = 0;
    p.emedelay = 0.f;
    p.dttol = 3.f;
    p.n2pass = 1;
    p.nranera = 6;
    p.naggressive = 0;
    p.nrobust = false;
    p.nexp_decode = 0;
    p.max_drift = 0;
    put (p.datetime, sizeof p.datetime, slot_start.toString ("yyyy-MMM-dd hh:mm").toLatin1 ());
    // as MainWindow::decode (): a DX call of fewer than 3 characters has no base call
    auto const dx_call = context_.dxCall.trimmed ().toUpper ();
    put (p.mycall, sizeof p.mycall, context_.myCall.toLatin1 ());
    put (p.mygrid, sizeof p.mygrid, context_.myGrid.toLatin1 ());
    put (p.hiscall, sizeof p.hiscall, dx_call.toLatin1 ());
    put (p.hisgrid, sizeof p.hisgrid, context_.dxGrid.toLatin1 ());
    put (p.mybcall, sizeof p.mybcall, Radio::base_callsign (context_.myCall).toLatin1 ());
    put (p.hisbcall, sizeof p.hisbcall
         , dx_call.size () < 3 ? QByteArray {} : Radio::base_callsign (dx_call).toLatin1 ());
    p.b_even_seq = 0 == p.nutc % 10;
    p.b_superfox = false;
    p.yymmdd = -1;
    p.lmultift8 = false;        // the standard FT8 decoder

    auto * to = static_cast<char *> (memory_.data ());
    if (!to) return;
    // everything but the three numbers that steer jt9, which are set below
    auto const skip = offsetof (dec_data_t, ss);
    memory_.lock ();
    std::memcpy (to + skip, reinterpret_cast<char const *> (&dec_data) + skip, sizeof (dec_data_t) - skip);
    memory_.unlock ();
    busy_ = true;
    setIpc (halfSymbol, 1, -1); // go
  }

  void Decoder::endPass ()
  {
    busy_ = false;
    setIpc (-1, -1, 1);         // tells jt9 its output was read; it then waits for the next pass
  }

  void Decoder::readOutput ()
  {
    while (process_->canReadLine ())
      {
        handleLine (process_->readLine ());
      }
  }

  void Decoder::handleLine (QByteArray const& raw)
  {
    auto const line = QString::fromUtf8 (raw).remove ('\r').remove ('\n');

    if (line.contains ("<DecodeFinished>"))
      {
        if (!busy_) return;     // of a pass that was given up
        endPass ();
        DecodePassFinished pass;
        pass.slot = passSlot_;
        pass.lastPass = last_pass == passHalfSymbol_;
        pass.decoded = decodedInSlot_;
        Q_EMIT passFinished (pass);
        if (pass.lastPass)
          {
            Q_EMIT note (QString {"decoder: %1 decoded in the slot of %2"}.arg (decodedInSlot_)
                         .arg (QDateTime::fromMSecsSinceEpoch (passSlot_.startMs, Qt::UTC).toString ("hh:mm:ss")));
          }
        return;
      }

    // One decoded FT8 message, as lib/decoder.f90 (ft8_decoded) writes it:
    //   hhmmss snr(4) dt(5) hz(5) " ~ " space text(37) space annotation(2)
    bool utc_ok {false};
    bool snr_ok {false};
    bool dt_ok {false};
    bool hz_ok {false};
    line.left (6).toInt (&utc_ok);
    auto const snr = line.mid (6, 4).trimmed ().toInt (&snr_ok);
    auto const dt = line.mid (10, 5).trimmed ().toFloat (&dt_ok);
    auto const hz = line.mid (15, 5).trimmed ().toInt (&hz_ok);
    if (line.size () < 25 || line.mid (20, 3) != " ~ " || !utc_ok || !snr_ok || !dt_ok || !hz_ok)
      {
        // anything else jt9 says belongs in the log
        if (!line.trimmed ().isEmpty ()) Q_EMIT note ("decoder: " + line.trimmed ());
        return;
      }

    DecodedMessage message;
    message.slot = passSlot_;
    message.mode = Modes::FT8;
    message.snrDb = snr;
    message.dtS = dt;
    message.offsetHz = hz;
    auto text = line.mid (24, 37);
    auto const annotation = line.mid (62, 2);
    if (2 == annotation.size () && 'a' == annotation[0] && annotation[1].isDigit ())
      {
        message.apType = annotation[1].digitValue ();
        // with a-priori decoding the decoder marks low confidence in the last column
        if (37 == text.size () && '?' == text[36])
          {
            message.lowConfidence = true;
            text.chop (1);
          }
      }
    while (text.endsWith (' ')) text.chop (1);
    message.text = text;
    ++decodedInSlot_;
    Q_EMIT received (message);
  }
}
