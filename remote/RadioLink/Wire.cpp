#include "Wire.hpp"

#include <cmath>
#include <limits>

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
