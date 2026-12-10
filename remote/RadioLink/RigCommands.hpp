#ifndef RADIO_LINK_RIG_COMMANDS_HPP__
#define RADIO_LINK_RIG_COMMANDS_HPP__

#include <QMetaType>

/**
 * @file
 * @ingroup radiolink
 * @brief L3 Rig commands: from WSJT-X to the Radio PC, passed on to the radio.
 *
 * Updated interface (remote/doc/SAD.md Part 2, L3). It takes the place of
 * the in-program rig interface (Transceiver/Transceiver.hpp as used
 * through Configuration), with WSJT-X stating what it wants in on-air
 * terms and the Radio PC deciding how to achieve it (rule 5).
 *
 * The operations are RadioLink::Link::tune(),
 * RadioLink::Link::setFrequency(), RadioLink::Link::setMode(),
 * RadioLink::Link::setTuner() and RadioLink::Link::setTxAttenuation().
 * Each takes a sequence number that RadioLink::Status::commandSequence
 * returns, the mechanism Transceiver::set() and Transceiver::update()
 * use today to tell an answer from an older status still in transit.
 */

namespace RadioLink
{
  /**
   * @ingroup radiolink
   * @brief The kinds of tuning WSJT-X can ask for.
   *
   * WSJT-X sends the same command for both kinds and the Radio PC routes
   * it. Each kind is limited in time on the Radio PC.
   */
  enum class TuneType
  {
    /**
     * @brief A tuning carrier produced by the Radio PC's modulator and
     * keying, as the Tune button does today.
     */
    carrier,

    /**
     * @brief A tune cycle of the radio's antenna tuner, started
     * through Hamlib, as the ATU tune control does today.
     */
    antennaTuner
  };
}

Q_DECLARE_METATYPE (RadioLink::TuneType);

#endif
