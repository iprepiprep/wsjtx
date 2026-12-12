#include "Wire.hpp"

#include <cmath>
#include <limits>
#include <cstddef>

#include <QDataStream>
#include <QIODevice>
#include <QJsonDocument>
#include <QJsonValue>

namespace
{
  // JSON numbers are doubles: whole numbers are exact up to 2^53,
  // which is far beyond any frequency in Hz or any start time in ms
  bool to_whole_number (QJsonValue const& value, double max, double * result)
  {
    if (!value.isDouble ()) return false;
    auto const number = value.toDouble ();
    if (!(number >= 0.) || number > max || std::floor (number) != number) return false;
    *result = number;
    return true;
  }

  bool to_unsigned (QJsonValue const& value, unsigned * result)
  {
    double number;
    if (!to_whole_number (value, std::numeric_limits<unsigned>::max (), &number)) return false;
    *result = static_cast<unsigned> (number);
    return true;
  }

  void put_slot (QJsonObject * message, RadioLink::Slot const& slot)
  {
    (*message)["slotStartMs"] = static_cast<double> (slot.startMs);
    (*message)["slotPeriodMs"] = static_cast<double> (slot.periodMs);
  }

  bool to_slot (QJsonObject const& message, RadioLink::Slot * slot)
  {
    double start;
    unsigned period;
    if (!to_whole_number (message.value ("slotStartMs"), 9007199254740992., &start)
        || !to_unsigned (message.value ("slotPeriodMs"), &period) || !period)
      {
        return false;
      }
    slot->startMs = static_cast<qint64> (start);
    slot->periodMs = period;
    return true;
  }

  char const * const outcome_names[] {"started", "completed", "refused", "aborted"};
  char const * const cause_names[] {"none", "stopRequested", "slotTooLate", "highSwr", "subBandLimit"
                                    , "txInhibit", "tuneTimeLimit", "rigFault"};

  template<typename T, std::size_t N>
  bool to_enum (QJsonValue const& value, char const * const (&names)[N], T * result)
  {
    auto const name = value.toString ();
    for (std::size_t i = 0; i < N; ++i)
      {
        if (name == names[i])
          {
            *result = static_cast<T> (i);
            return true;
          }
      }
    return false;
  }

  // the binary frame of a spectrum row, see Wire.hpp
  quint32 const spectrum_magic {0x364C5257};
  int const spectrum_header_size {36};
  qint16 const spectrum_zero {-32768};
}

namespace RadioLink
{
  namespace Wire
  {
    QString toText (QJsonObject const& message)
    {
      return QString::fromUtf8 (QJsonDocument {message}.toJson (QJsonDocument::Compact));
    }

    bool fromText (QString const& text, QJsonObject * message)
    {
      auto const document = QJsonDocument::fromJson (text.toUtf8 ());
      if (!document.isObject ()) return false;
      *message = document.object ();
      return true;
    }

    QString operation (QJsonObject const& message)
    {
      return message.value ("op").toString ();
    }

    QJsonObject hello (quint64 nodeInstance)
    {
      QJsonObject message;
      message["op"] = Op::hello;
      message["protocol"] = protocolVersion;
      message["nodeInstance"] = static_cast<double> (nodeInstance);
      return message;
    }

    bool toHello (QJsonObject const& message, int * protocol, quint64 * nodeInstance)
    {
      unsigned version;
      double instance;
      if (!to_unsigned (message.value ("protocol"), &version)
          || !to_whole_number (message.value ("nodeInstance"), 9007199254740992., &instance))
        {
          return false;
        }
      *protocol = static_cast<int> (version);
      *nodeInstance = static_cast<quint64> (instance);
      return true;
    }

    QJsonObject status (Status const& status)
    {
      QJsonObject message;
      message["op"] = Op::status;
      message["seq"] = static_cast<double> (status.commandSequence);
      message["rigOnline"] = status.rigOnline;
      message["rigError"] = status.rigError;
      message["dialHz"] = static_cast<double> (status.dialFrequency);
      message["transmitting"] = status.transmitting;
      message["tuning"] = status.tuning;
      message["signalLevel"] = status.signalLevel;
      message["powerMw"] = static_cast<double> (status.powerMw);
      message["swrTimes100"] = static_cast<double> (status.swrTimes100);
      message["alc"] = status.alc;
      message["tunerOn"] = status.tunerOn;
      message["tunerTuning"] = status.tunerTuning;
      message["tunerTuneCapable"] = status.tunerTuneCapable;
      message["tunerSwitchCapable"] = status.tunerSwitchCapable;
      return message;
    }

    Status toStatus (QJsonObject const& message)
    {
      Status status;
      double number;
      to_unsigned (message.value ("seq"), &status.commandSequence);
      status.rigOnline = message.value ("rigOnline").toBool (status.rigOnline);
      status.rigError = message.value ("rigError").toString ();
      if (to_whole_number (message.value ("dialHz"), 9007199254740992., &number))
        {
          status.dialFrequency = static_cast<Radio::Frequency> (number);
        }
      status.transmitting = message.value ("transmitting").toBool (status.transmitting);
      status.tuning = message.value ("tuning").toBool (status.tuning);
      status.signalLevel = message.value ("signalLevel").toInt (status.signalLevel);
      to_unsigned (message.value ("powerMw"), &status.powerMw);
      to_unsigned (message.value ("swrTimes100"), &status.swrTimes100);
      status.alc = message.value ("alc").toDouble (status.alc);
      status.tunerOn = message.value ("tunerOn").toBool (status.tunerOn);
      status.tunerTuning = message.value ("tunerTuning").toBool (status.tunerTuning);
      status.tunerTuneCapable = message.value ("tunerTuneCapable").toBool (status.tunerTuneCapable);
      status.tunerSwitchCapable = message.value ("tunerSwitchCapable").toBool (status.tunerSwitchCapable);
      return status;
    }

    QJsonObject setFrequency (Radio::Frequency dialFrequency, unsigned sequenceNumber)
    {
      QJsonObject message;
      message["op"] = Op::setFrequency;
      message["hz"] = static_cast<double> (dialFrequency);
      message["seq"] = static_cast<double> (sequenceNumber);
      return message;
    }

    bool toSetFrequency (QJsonObject const& message, Radio::Frequency * dialFrequency, unsigned * sequenceNumber)
    {
      double hz;
      if (!to_whole_number (message.value ("hz"), 9007199254740992., &hz) || hz < 1.
          || !to_unsigned (message.value ("seq"), sequenceNumber))
        {
          return false;
        }
      *dialFrequency = static_cast<Radio::Frequency> (hz);
      return true;
    }

    QJsonObject tune (TuneType type, bool on, unsigned sequenceNumber)
    {
      QJsonObject message;
      message["op"] = Op::tune;
      message["type"] = TuneType::antennaTuner == type ? "antennaTuner" : "carrier";
      message["on"] = on;
      message["seq"] = static_cast<double> (sequenceNumber);
      return message;
    }

    bool toTune (QJsonObject const& message, TuneType * type, bool * on, unsigned * sequenceNumber)
    {
      auto const kind = message.value ("type").toString ();
      if (!message.value ("on").isBool () || !to_unsigned (message.value ("seq"), sequenceNumber)
          || ("antennaTuner" != kind && "carrier" != kind))
        {
          return false;
        }
      *type = "antennaTuner" == kind ? TuneType::antennaTuner : TuneType::carrier;
      *on = message.value ("on").toBool ();
      return true;
    }

    QJsonObject setTuner (bool on, unsigned sequenceNumber)
    {
      QJsonObject message;
      message["op"] = Op::setTuner;
      message["on"] = on;
      message["seq"] = static_cast<double> (sequenceNumber);
      return message;
    }

    bool toSetTuner (QJsonObject const& message, bool * on, unsigned * sequenceNumber)
    {
      if (!message.value ("on").isBool () || !to_unsigned (message.value ("seq"), sequenceNumber))
        {
          return false;
        }
      *on = message.value ("on").toBool ();
      return true;
    }

    QJsonObject listeningContext (ListeningContext const& context)
    {
      QJsonObject message;
      message["op"] = Op::listeningContext;
      message["myCall"] = context.myCall;
      message["myGrid"] = context.myGrid;
      message["dxCall"] = context.dxCall;
      message["dxGrid"] = context.dxGrid;
      message["qsoProgress"] = static_cast<int> (context.qsoProgress);
      message["rxHz"] = context.rxOffsetHz;
      message["txHz"] = context.txOffsetHz;
      message["lowHz"] = context.decodeLowHz;
      message["highHz"] = context.decodeHighHz;
      message["depth"] = context.decodeDepth;
      message["ap"] = context.aPriori;
      return message;
    }

    bool toListeningContext (QJsonObject const& message, ListeningContext * context)
    {
      ListeningContext result;
      QString * const texts[] {&result.myCall, &result.myGrid, &result.dxCall, &result.dxGrid};
      char const * const text_names[] {"myCall", "myGrid", "dxCall", "dxGrid"};
      for (auto i = 0; i < 4; ++i)
        {
          auto const value = message.value (text_names[i]);
          if (!value.isString () || value.toString ().size () > 16) return false;
          *texts[i] = value.toString ();
        }
      unsigned progress {0}, rx {0}, tx {0}, low {0}, high {0}, depth {0};
      if (!to_unsigned (message.value ("qsoProgress"), &progress) || progress > 5u
          || !to_unsigned (message.value ("rxHz"), &rx) || rx > 20000u
          || !to_unsigned (message.value ("txHz"), &tx) || tx > 20000u
          || !to_unsigned (message.value ("lowHz"), &low)
          || !to_unsigned (message.value ("highHz"), &high) || high > 20000u || low >= high
          || !to_unsigned (message.value ("depth"), &depth) || depth < 1u || depth > 3u
          || !message.value ("ap").isBool ())
        {
          return false;
        }
      result.qsoProgress = static_cast<QsoProgress> (progress);
      result.rxOffsetHz = static_cast<int> (rx);
      result.txOffsetHz = static_cast<int> (tx);
      result.decodeLowHz = static_cast<int> (low);
      result.decodeHighHz = static_cast<int> (high);
      result.decodeDepth = static_cast<int> (depth);
      result.aPriori = message.value ("ap").toBool ();
      *context = result;
      return true;
    }

    QJsonObject setTxAttenuation (qreal attenuationDb, unsigned sequenceNumber)
    {
      QJsonObject message;
      message["op"] = Op::setTxAttenuation;
      message["db"] = attenuationDb;
      message["seq"] = static_cast<double> (sequenceNumber);
      return message;
    }

    bool toSetTxAttenuation (QJsonObject const& message, qreal * attenuationDb, unsigned * sequenceNumber)
    {
      auto const db = message.value ("db");
      if (!db.isDouble () || !(db.toDouble () >= 0.) || !to_unsigned (message.value ("seq"), sequenceNumber))
        {
          return false;
        }
      *attenuationDb = db.toDouble ();
      return true;
    }

    QJsonObject send (SendRequest const& request)
    {
      QJsonObject message;
      message["op"] = Op::send;
      put_slot (&message, request.slot);
      message["text"] = request.text;
      message["hz"] = request.offsetHz;
      return message;
    }

    bool toSend (QJsonObject const& message, SendRequest * request)
    {
      SendRequest result;
      unsigned hz;
      if (!to_slot (message, &result.slot) || !message.value ("text").isString ()
          || !to_unsigned (message.value ("hz"), &hz) || hz > 20000u)
        {
          return false;
        }
      result.text = message.value ("text").toString ();
      result.offsetHz = static_cast<int> (hz);
      *request = result;
      return true;
    }

    QJsonObject stop ()
    {
      QJsonObject message;
      message["op"] = Op::stop;
      return message;
    }

    QJsonObject transmitReport (TransmitReport const& report)
    {
      QJsonObject message;
      message["op"] = Op::transmitReport;
      message["kind"] = TransmitKind::tuneCarrier == report.kind ? "tuneCarrier" : "message";
      message["slotStartMs"] = static_cast<double> (qMax (qint64 (0), report.slot.startMs));
      message["slotPeriodMs"] = static_cast<double> (report.slot.periodMs);
      message["text"] = report.text;
      message["hz"] = report.offsetHz;
      message["outcome"] = outcome_names[static_cast<int> (report.outcome)];
      message["cause"] = cause_names[static_cast<int> (report.cause)];
      message["late"] = report.late;
      return message;
    }

    bool toTransmitReport (QJsonObject const& message, TransmitReport * report)
    {
      TransmitReport result;
      auto const kind = message.value ("kind").toString ();
      if (("message" != kind && "tuneCarrier" != kind)
          || !to_enum (message.value ("outcome"), outcome_names, &result.outcome))
        {
          return false;
        }
      result.kind = "tuneCarrier" == kind ? TransmitKind::tuneCarrier : TransmitKind::message;
      to_enum (message.value ("cause"), cause_names, &result.cause);
      to_slot (message, &result.slot); // a tuning carrier has none
      result.text = message.value ("text").toString ();
      result.offsetHz = message.value ("hz").toInt ();
      result.late = message.value ("late").toBool ();
      *report = result;
      return true;
    }

    QJsonObject decoded (DecodedMessage const& decoded)
    {
      QJsonObject message;
      message["op"] = Op::decoded;
      put_slot (&message, decoded.slot);
      message["mode"] = Modes::name (decoded.mode);
      message["snr"] = decoded.snrDb;
      message["dt"] = std::round (10. * decoded.dtS) / 10.; // the decoder gives tenths of a second
      message["hz"] = decoded.offsetHz;
      message["text"] = decoded.text;
      message["lowConfidence"] = decoded.lowConfidence;
      message["ap"] = decoded.apType;
      return message;
    }

    bool toDecoded (QJsonObject const& message, DecodedMessage * decoded)
    {
      DecodedMessage result;
      auto const mode = message.value ("mode").toString ();
      if (!to_slot (message, &result.slot) || mode.isEmpty () || !message.value ("text").isString ())
        {
          return false;
        }
      result.mode = Modes::value (mode);
      result.snrDb = message.value ("snr").toInt ();
      result.dtS = static_cast<float> (message.value ("dt").toDouble ());
      result.offsetHz = message.value ("hz").toInt ();
      result.text = message.value ("text").toString ();
      result.lowConfidence = message.value ("lowConfidence").toBool ();
      result.apType = message.value ("ap").toInt ();
      *decoded = result;
      return true;
    }

    QJsonObject passFinished (DecodePassFinished const& pass)
    {
      QJsonObject message;
      message["op"] = Op::passFinished;
      put_slot (&message, pass.slot);
      message["lastPass"] = pass.lastPass;
      message["decoded"] = pass.decoded;
      return message;
    }

    bool toPassFinished (QJsonObject const& message, DecodePassFinished * pass)
    {
      DecodePassFinished result;
      if (!to_slot (message, &result.slot)) return false;
      result.lastPass = message.value ("lastPass").toBool ();
      result.decoded = message.value ("decoded").toInt ();
      *pass = result;
      return true;
    }

    QJsonObject error (QString const& text)
    {
      QJsonObject message;
      message["op"] = Op::error;
      message["text"] = text;
      return message;
    }

    QByteArray spectrum (SpectrumRow const& row)
    {
      QByteArray frame;
      frame.reserve (spectrum_header_size + 2 * row.bins.size ());
      QDataStream out {&frame, QIODevice::WriteOnly};
      out.setByteOrder (QDataStream::LittleEndian);
      out.setFloatingPointPrecision (QDataStream::SinglePrecision);
      out << spectrum_magic << row.slot.startMs << row.slot.periodMs << qint32 (row.halfSymbol)
          << row.binHz << row.rxLevelDb << row.rxPeakDb << quint32 (row.bins.size ());
      for (auto const value : row.bins)
        {
          qint16 packed {spectrum_zero};
          if (value > 0.f)
            {
              auto const scaled = std::round (1000.f * std::log10 (value));
              packed = static_cast<qint16> (qBound (-32767.f, scaled, 32767.f));
            }
          out << packed;
        }
      return frame;
    }

    bool toSpectrum (QByteArray const& frame, SpectrumRow * row)
    {
      if (frame.size () < spectrum_header_size) return false;
      QDataStream in {frame};
      in.setByteOrder (QDataStream::LittleEndian);
      in.setFloatingPointPrecision (QDataStream::SinglePrecision);
      quint32 magic;
      qint32 half_symbol;
      quint32 count;
      SpectrumRow result;
      in >> magic >> result.slot.startMs >> result.slot.periodMs >> half_symbol
         >> result.binHz >> result.rxLevelDb >> result.rxPeakDb >> count;
      if (spectrum_magic != magic || !(result.binHz > 0.f)
          || qint64 (frame.size ()) != spectrum_header_size + 2 * qint64 (count))
        {
          return false;
        }
      result.halfSymbol = half_symbol;
      result.bins.resize (static_cast<int> (count));
      for (auto& value : result.bins)
        {
          qint16 packed;
          in >> packed;
          value = spectrum_zero == packed ? 0.f : std::pow (10.f, packed / 1000.f);
        }
      *row = result;
      return true;
    }
  }
}
