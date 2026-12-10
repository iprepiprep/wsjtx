#ifndef RADIO_LINK_SLOT_HPP__
#define RADIO_LINK_SLOT_HPP__

#include <QtGlobal>
#include <QMetaType>

/**
 * @file
 * @ingroup radiolink
 * @brief Identity of one transmit/receive period on the radio link.
 */

namespace RadioLink
{
  /**
   * @ingroup radiolink
   * @brief One transmit/receive period ("slot"), named by the Radio PC clock.
   *
   * The Radio PC's clock defines the slots (remote/doc/SAD.md Part 2, rule 2).
   * Every decoded message (L1), send request (L2) and transmit report
   * (L4) names its slot with this type, so the two ends never rely on
   * having the same time of day.
   *
   * Slots are aligned to the UTC epoch: a slot starts where
   * `startMs % periodMs == 0`. Every period in use divides a day an
   * even number of times, so this gives the same boundaries and the
   * same first/second alternation as the day-based arithmetic the
   * program uses today.
   */
  struct Slot
  {
    /**
     * @brief Start of the slot in ms since 1970-01-01T00:00:00Z, by the
     * Radio PC clock. Negative when not set.
     */
    qint64 startMs {-1};

    /**
     * @brief Length of the slot in ms, for example 15000 for FT8 and
     * 7500 for FT4. Zero when not set.
     */
    quint32 periodMs {0};

    /** @brief True when both fields are set and the start lies on a slot boundary. */
    bool isValid () const
    {
      return periodMs > 0 && startMs >= 0 && 0 == startMs % qint64 (periodMs);
    }

    /**
     * @brief Number of whole periods between the epoch and this slot.
     * @pre isValid()
     */
    qint64 index () const {return startMs / qint64 (periodMs);}

    /**
     * @brief True for the first slot of each pair of slots.
     *
     * Corresponds to today's "Tx even/1st" choice: a station set to
     * transmit first transmits in the slots for which this is true.
     * @pre isValid()
     */
    bool isFirst () const {return 0 == index () % 2;}

    /**
     * @brief The slot that follows this one.
     * @pre isValid()
     */
    Slot next () const
    {
      Slot result {*this};
      result.startMs += periodMs;
      return result;
    }
  };

  /** @brief Two slots are equal when they start at the same time and have the same length. */
  inline bool operator == (Slot const& lhs, Slot const& rhs)
  {
    return lhs.startMs == rhs.startMs && lhs.periodMs == rhs.periodMs;
  }

  /** @brief Negation of operator==(Slot const&, Slot const&). */
  inline bool operator != (Slot const& lhs, Slot const& rhs)
  {
    return !(lhs == rhs);
  }
}

Q_DECLARE_METATYPE (RadioLink::Slot);

#endif
