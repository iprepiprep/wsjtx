#ifndef RADIO_LINK_WIRE_HPP__
#define RADIO_LINK_WIRE_HPP__

#include <QString>
#include <QByteArray>
#include <QJsonObject>

#include "Radio.hpp"
#include "Status.hpp"
#include "ListeningContext.hpp"
#include "Spectrum.hpp"
#include "Receive.hpp"
#include "Send.hpp"
#include "RigCommands.hpp"

/**
 * @file
 * @ingroup radiolink
 * @brief How the operations of the radio link are written on the
 * connection between wsjtx.exe and rig.exe.
 *
 * The connection is a WebSocket that rig.exe listens on. Every
 * message is one text frame holding one JSON object. Its member "op"
 * names the operation.
 *
 * Only the operations listed here are carried so far. The other
 * operations of RadioLink::Link have no message yet.
 *
 * | "op"         | Direction        | Other members                           | Operation                         |
 * |--------------|------------------|-----------------------------------------|-----------------------------------|
 * | hello        | rig.exe to wsjtx.exe | protocol, nodeInstance                 | L7, sent once after connecting    |
 * | status       | rig.exe to wsjtx.exe | seq and the members of RadioLink::Status | L4 RadioLink::Link::statusChanged() |
 * | setFrequency | wsjtx.exe to rig.exe | hz, seq                                | L3 RadioLink::Link::setFrequency() |
 * | tune         | wsjtx.exe to rig.exe | type ("carrier" or "antennaTuner"), on, seq | L3 RadioLink::Link::tune()   |
 * | setTuner     | wsjtx.exe to rig.exe | on, seq                                | L3 RadioLink::Link::setTuner()    |
 * | setTxAttenuation | wsjtx.exe to rig.exe | db, seq                            | L3 RadioLink::Link::setTxAttenuation() |
 * | send         | wsjtx.exe to rig.exe | slotStartMs, slotPeriodMs, text, hz    | L2 RadioLink::Link::send()        |
 * | stop         | wsjtx.exe to rig.exe | none                                   | L2 RadioLink::Link::stop()        |
 * | listeningContext | wsjtx.exe to rig.exe | myCall, myGrid, dxCall, dxGrid, qsoProgress (0 to 5), rxHz, txHz, lowHz, highHz, depth (1 to 3), ap | L5 RadioLink::Link::setListeningContext() |
 * | transmitReport | rig.exe to wsjtx.exe | kind, slotStartMs, slotPeriodMs, text, hz, outcome, cause, late | L4 RadioLink::Link::transmitReport() |
 * | decoded      | rig.exe to wsjtx.exe | slotStartMs, slotPeriodMs, mode, snr, dt, hz, text, lowConfidence, ap | L1 RadioLink::Link::received() |
 * | passFinished | rig.exe to wsjtx.exe | slotStartMs, slotPeriodMs, lastPass, decoded | L1 RadioLink::Link::passFinished() |
 * | error        | rig.exe to wsjtx.exe | text                                  | a message rig.exe could not act on |
 * | (binary)     | rig.exe to wsjtx.exe | see below                              | L6 RadioLink::Link::spectrum()    |
 *
 * "seq" is the sequence number of a rig command. Each connection
 * counts its own commands: the "seq" of a status message is the
 * number of the last command of that same connection that the status
 * reflects, and 0 before its first command.
 *
 * The status members are rigOnline, rigError, dialHz, transmitting,
 * tuning, signalLevel, powerMw, swrTimes100, alc, tunerOn,
 * tunerTuning, tunerTuneCapable and tunerSwitchCapable.
 *
 * In a transmitReport, "kind" is "message" or "tuneCarrier", "outcome"
 * is "started", "completed", "refused" or "aborted", and "cause" is
 * "none", "stopRequested", "slotTooLate", "highSwr", "subBandLimit",
 * "txInhibit", "tuneTimeLimit" or "rigFault". A tuning carrier has no
 * slot: its slotPeriodMs is 0.
 * RadioLink::Status::mode and RadioLink::Status::clock are not
 * carried yet.
 *
 * One operation is not JSON: a row of spectrum data (L6
 * RadioLink::Link::spectrum()) is sent from rig.exe to wsjtx.exe as a
 * binary frame, because there are several rows a second with
 * thousands of values each. All numbers are little-endian:
 *
 * | Bytes | Type    | Content                                              |
 * |-------|---------|------------------------------------------------------|
 * | 4     | uint32  | 0x364C5257, the characters "WRL6"                    |
 * | 8     | int64   | start of the slot, ms since 1970 (Radio PC clock)    |
 * | 4     | uint32  | length of the slot in ms                             |
 * | 4     | int32   | position of the row in the slot (halfSymbol)         |
 * | 4     | float32 | width of one bin in Hz                               |
 * | 4     | float32 | receive level in dB                                  |
 * | 4     | float32 | receive peak in dB                                   |
 * | 4     | uint32  | number of bins, n                                    |
 * | 2 * n | int16   | one per bin: 100 * 10 * log10 (value), -32768 for 0  |
 *
 * There is no authentication and no encryption yet (remote/doc/SAD.md
 * Part 2, rule 8 and open decision 4).
 */

namespace RadioLink
{
  /**
   * @ingroup radiolink
   * @brief Encoding and decoding of the radio link's messages.
   */
  namespace Wire
  {
    /** @brief Version of the message set. Both ends must use the same one. */
    constexpr int protocolVersion {6};

    /** @brief TCP port rig.exe listens on unless told otherwise. */
    constexpr quint16 defaultPort {2242};

    /** @brief Values of the "op" member. */
    namespace Op
    {
      char const * const hello {"hello"};
      char const * const status {"status"};
      char const * const setFrequency {"setFrequency"};
      char const * const tune {"tune"};
      char const * const setTuner {"setTuner"};
      char const * const setTxAttenuation {"setTxAttenuation"};
      char const * const send {"send"};
      char const * const stop {"stop"};
      char const * const listeningContext {"listeningContext"};
      char const * const transmitReport {"transmitReport"};
      char const * const decoded {"decoded"};
      char const * const passFinished {"passFinished"};
      char const * const error {"error"};
    }

    /** @brief The text frame for a message. */
    QString toText (QJsonObject const& message);

    /**
     * @brief Read a text frame.
     * @param text The frame as received.
     * @param message Receives the message.
     * @return False when the frame is not one JSON object.
     */
    bool fromText (QString const& text, QJsonObject * message);

    /** @brief The "op" member of a message; empty when it has none. */
    QString operation (QJsonObject const& message);

    /**
     * @brief The message rig.exe sends once after a connection is made.
     * @param nodeInstance See RadioLink::ConnectionStatus::nodeInstance.
     */
    QJsonObject hello (quint64 nodeInstance);

    /**
     * @brief Read a hello message.
     * @param message The message.
     * @param protocol Receives the protocol version of the sender.
     * @param nodeInstance Receives the node instance.
     * @return False when a member is missing or has the wrong type.
     */
    bool toHello (QJsonObject const& message, int * protocol, quint64 * nodeInstance);

    /** @brief The message for RadioLink::Link::statusChanged(). */
    QJsonObject status (Status const& status);

    /**
     * @brief Read a status message.
     *
     * Members that are missing keep the default of RadioLink::Status.
     */
    Status toStatus (QJsonObject const& message);

    /** @brief The message for RadioLink::Link::setFrequency(). */
    QJsonObject setFrequency (Radio::Frequency dialFrequency, unsigned sequenceNumber);

    /**
     * @brief Read a setFrequency message.
     * @param message The message.
     * @param dialFrequency Receives the dial frequency in Hz.
     * @param sequenceNumber Receives the sequence number.
     * @return False when a member is missing, has the wrong type or is
     * out of range.
     */
    bool toSetFrequency (QJsonObject const& message, Radio::Frequency * dialFrequency, unsigned * sequenceNumber);

    /** @brief The message for RadioLink::Link::tune(). */
    QJsonObject tune (TuneType type, bool on, unsigned sequenceNumber);

    /**
     * @brief Read a tune message.
     * @return False when a member is missing, has the wrong type or is
     * not a known kind of tuning.
     */
    bool toTune (QJsonObject const& message, TuneType * type, bool * on, unsigned * sequenceNumber);

    /** @brief The message for RadioLink::Link::setTuner(). */
    QJsonObject setTuner (bool on, unsigned sequenceNumber);

    /**
     * @brief Read a setTuner message.
     * @return False when a member is missing or has the wrong type.
     */
    bool toSetTuner (QJsonObject const& message, bool * on, unsigned * sequenceNumber);

    /** @brief The message for RadioLink::Link::setListeningContext(). */
    QJsonObject listeningContext (ListeningContext const& context);

    /**
     * @brief Read a listeningContext message.
     * @return False when a member is missing, has the wrong type or
     * is out of range: a text longer than 16 characters, a QSO
     * progress outside 0 to 5, an offset outside 0 to 20000 Hz, a
     * decode range that is empty or a depth outside 1 to 3.
     */
    bool toListeningContext (QJsonObject const& message, ListeningContext * context);

    /** @brief The message for RadioLink::Link::setTxAttenuation(). */
    QJsonObject setTxAttenuation (qreal attenuationDb, unsigned sequenceNumber);

    /**
     * @brief Read a setTxAttenuation message.
     * @return False when a member is missing, has the wrong type or
     * the attenuation is below 0.
     */
    bool toSetTxAttenuation (QJsonObject const& message, qreal * attenuationDb, unsigned * sequenceNumber);

    /** @brief The message for RadioLink::Link::send(). */
    QJsonObject send (SendRequest const& request);

    /**
     * @brief Read a send message.
     * @return False when the slot, the text or the offset is missing
     * or cannot be used.
     */
    bool toSend (QJsonObject const& message, SendRequest * request);

    /** @brief The message for RadioLink::Link::stop(). */
    QJsonObject stop ();

    /** @brief The message for RadioLink::Link::transmitReport(). */
    QJsonObject transmitReport (TransmitReport const& report);

    /**
     * @brief Read a transmitReport message.
     * @return False when the kind or the outcome is missing or not known.
     */
    bool toTransmitReport (QJsonObject const& message, TransmitReport * report);

    /** @brief The message for RadioLink::Link::received(). */
    QJsonObject decoded (DecodedMessage const& message);

    /**
     * @brief Read a decoded message.
     * @return False when the slot, the mode or the text is missing or
     * cannot be used.
     */
    bool toDecoded (QJsonObject const& message, DecodedMessage * decoded);

    /** @brief The message for RadioLink::Link::passFinished(). */
    QJsonObject passFinished (DecodePassFinished const& pass);

    /**
     * @brief Read a passFinished message.
     * @return False when the slot is missing or cannot be used.
     */
    bool toPassFinished (QJsonObject const& message, DecodePassFinished * pass);

    /**
     * @brief The message rig.exe answers with when it cannot act on a message.
     * @param text What was wrong, in words.
     */
    QJsonObject error (QString const& text);

    /** @brief The binary frame for RadioLink::Link::spectrum(). */
    QByteArray spectrum (SpectrumRow const& row);

    /**
     * @brief Read a binary frame that holds a row of spectrum data.
     * @param frame The frame as received.
     * @param row Receives the row.
     * @return False when the frame is not a complete spectrum frame.
     */
    bool toSpectrum (QByteArray const& frame, SpectrumRow * row);
  }
}

#endif
