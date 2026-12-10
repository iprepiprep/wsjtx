#ifndef RADIO_LINK_RECEIVE_HPP__
#define RADIO_LINK_RECEIVE_HPP__

#include <QString>
#include <QMetaType>

#include "models/Modes.hpp"
#include "Slot.hpp"

/**
 * @file
 * @ingroup radiolink
 * @brief L1 Receive: decoded messages, from the Radio PC to WSJT-X.
 *
 * Updated interface (remote/doc/SAD.md Part 2, L1). Today the decoder's
 * output lines are read inside the program; here the same content
 * crosses the radio link as separate values.
 *
 * The operations that carry these types are RadioLink::Link::received()
 * and RadioLink::Link::passFinished().
 */

namespace RadioLink
{
  /**
   * @ingroup radiolink
   * @brief One message decoded on the Radio PC.
   *
   * Carries the fields of one line of today's decoder output (see
   * Decoder/decodedtext.h) as separate values, plus the slot the
   * message was received in.
   */
  struct DecodedMessage
  {
    /** @brief The slot in which the message was received. */
    Slot slot;

    /** @brief Mode the message was decoded as. Modes::ALL when not set. */
    Modes::Mode mode {Modes::ALL};

    /** @brief Signal-to-noise ratio in dB, as reported by the decoder. */
    int snrDb {0};

    /**
     * @brief Time offset of the signal from its nominal position in
     * the slot, in seconds (the DT column).
     */
    float dtS {0.f};

    /** @brief Audio offset of the signal above the dial frequency, in Hz. */
    int offsetHz {0};

    /** @brief Message text as the decoder produced it. */
    QString text;

    /**
     * @brief True when the decoder marked the message as low
     * confidence (the "?" marker of today's output).
     */
    bool lowConfidence {false};

    /**
     * @brief A-priori decoding type the decoder used, 0 when none (the
     * "aN" suffix of today's output).
     */
    int apType {0};
  };

  /**
   * @ingroup radiolink
   * @brief Marks the end of one decoder pass over a slot.
   *
   * The decoder works on a slot in more than one pass and delivers
   * messages as each pass finds them. This marker replaces today's
   * "<DecodeFinished>" output line.
   */
  struct DecodePassFinished
  {
    /** @brief The slot the pass worked on. */
    Slot slot;

    /**
     * @brief True for the last pass over the slot. No further
     * DecodedMessage for this slot follows it.
     */
    bool lastPass {false};

    /** @brief Number of messages decoded in the slot so far. */
    int decoded {0};
  };
}

Q_DECLARE_METATYPE (RadioLink::DecodedMessage);
Q_DECLARE_METATYPE (RadioLink::DecodePassFinished);

#endif
