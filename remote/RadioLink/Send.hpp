#ifndef RADIO_LINK_SEND_HPP__
#define RADIO_LINK_SEND_HPP__

#include <QString>
#include <QMetaType>

#include "Slot.hpp"

/**
 * @file
 * @ingroup radiolink
 * @brief L2 Send: a message to transmit, from WSJT-X to the Radio PC.
 *
 * New interface (remote/doc/SAD.md Part 2, L2). Today the transmit code
 * reads the message straight from the UI fields at transmit time, so
 * there is no interface to compare with.
 *
 * The operations that carry this type are RadioLink::Link::send() and
 * RadioLink::Link::stop().
 */

namespace RadioLink
{
  /**
   * @ingroup radiolink
   * @brief A request for one transmission in one named slot.
   *
   * The Radio PC encodes the text in the mode last set with
   * RadioLink::Link::setMode(), waits for the slot on its own clock,
   * keys the radio and transmits (remote/doc/SAD.md Part 2, rules 2 and 3).
   *
   * - One request gives one transmission. While Enable Tx is on, WSJT-X
   *   issues a request for each transmit slot.
   * - A second request for the same slot replaces the first, also
   *   after the transmission has begun. The Radio PC then continues at
   *   the correct position in the slot with the new message.
   * - A request that arrives after its slot began is started late, or
   *   refused once the slot is too far gone. Either result comes back
   *   as a RadioLink::TransmitReport.
   * - Without a request the Radio PC does not transmit.
   */
  struct SendRequest
  {
    /** @brief The slot to transmit in. */
    Slot slot;

    /**
     * @brief Message text. The Radio PC encodes it;
     * RadioLink::TransmitReport::text returns the text as encoded.
     */
    QString text;

    /**
     * @brief Audio offset above the dial frequency at which the signal
     * is to appear on the air, in Hz.
     *
     * How the Radio PC achieves it (for example by shifting the
     * transmit VFO) is not visible on the link.
     */
    int offsetHz {0};
  };
}

Q_DECLARE_METATYPE (RadioLink::SendRequest);

#endif
