#ifndef RADIO_LINK_CONNECTION_HPP__
#define RADIO_LINK_CONNECTION_HPP__

#include <QString>
#include <QMetaType>

/**
 * @file
 * @ingroup radiolink
 * @brief L7 Connection: connect, authenticate and watch the link, in both directions.
 *
 * New interface (remote/doc/SAD.md Part 2, L7). A transmitter is reachable
 * from the internet, so the Radio PC must know who is connected and
 * both ends must notice when the link is dead. Both ends prove who
 * they are and the connection is encrypted (rule 8).
 *
 * How the Radio PC is reached and how the ends authenticate are
 * settings of the implementation, not part of this interface (see
 * "Open decisions" in remote/doc/SAD.md Part 2).
 *
 * The operations are RadioLink::Link::open(), RadioLink::Link::close()
 * and RadioLink::Link::connectionChanged().
 */

namespace RadioLink
{
  /**
   * @ingroup radiolink
   * @brief State of the connection between WSJT-X and the Radio Node.
   */
  enum class ConnectionState
  {
    disconnected,  ///< No connection. No operation of the link has any effect on the other end.
    connecting,    ///< A connection is being set up or authenticated.
    connected      ///< Both ends are authenticated and the link watch sees the other end.
  };

  /**
   * @ingroup radiolink
   * @brief Connection state with what the link watch knows.
   */
  struct ConnectionStatus
  {
    /** @brief Current state. */
    ConnectionState state {ConnectionState::disconnected};

    /**
     * @brief Authenticated identity of the other end. Empty unless
     * state is RadioLink::ConnectionState::connected.
     */
    QString peer;

    /**
     * @brief A number that changes every time the Radio Node starts.
     *
     * A value different from the one of the previous connection tells
     * WSJT-X that the node restarted: its decoder memory is empty, it
     * holds no send request, and WSJT-X must send the listening context
     * again. Zero when not known.
     */
    quint64 nodeInstance {0};

    /**
     * @brief Round trip of the link last measured by the link watch,
     * in ms. Negative when not known.
     *
     * The sequencer's round trip must fit between the decodes of one
     * slot and the start of the next, so the operator needs to see it.
     */
    int roundTripMs {-1};

    /**
     * @brief Why the state is "disconnected", in words for the
     * operator, for example that authentication was refused or that
     * the other end stopped answering. Empty otherwise.
     */
    QString reason;
  };
}

Q_DECLARE_METATYPE (RadioLink::ConnectionState);
Q_DECLARE_METATYPE (RadioLink::ConnectionStatus);

#endif
