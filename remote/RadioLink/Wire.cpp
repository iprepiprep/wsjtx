#include "Wire.hpp"

#include <cmath>
#include <limits>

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

    QJsonObject error (QString const& text)
    {
      QJsonObject message;
      message["op"] = Op::error;
      message["text"] = text;
      return message;
    }
  }
}
