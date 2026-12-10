#ifndef RADIO_LINK_WIRE_HPP__
#define RADIO_LINK_WIRE_HPP__

#include <QString>
#include <QJsonObject>

#include "Radio.hpp"
#include "Status.hpp"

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
 * | error        | rig.exe to wsjtx.exe | text                                   | a message rig.exe could not act on |
 *
 * "seq" is the sequence number of a rig command. Each connection
 * counts its own commands: the "seq" of a status message is the
 * number of the last command of that same connection that the status
 * reflects, and 0 before its first command.
 *
 * The status members are rigOnline, rigError, dialHz, transmitting,
 * tuning, signalLevel, powerMw, swrTimes100, alc, tunerOn,
 * tunerTuning, tunerTuneCapable and tunerSwitchCapable.
 * RadioLink::Status::mode and RadioLink::Status::clock are not
 * carried yet.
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
    constexpr int protocolVersion {1};

    /** @brief TCP port rig.exe listens on unless told otherwise. */
    constexpr quint16 defaultPort {2242};

    /** @brief Values of the "op" member. */
    namespace Op
    {
      char const * const hello {"hello"};
      char const * const status {"status"};
      char const * const setFrequency {"setFrequency"};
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

    /**
     * @brief The message rig.exe answers with when it cannot act on a message.
     * @param text What was wrong, in words.
     */
    QJsonObject error (QString const& text);
  }
}

#endif
