#ifndef RADIO_LINK_STATUS_HPP__
#define RADIO_LINK_STATUS_HPP__

#include <QString>
#include <QMetaType>

#include "Radio.hpp"
#include "models/Modes.hpp"
#include "Slot.hpp"

/**
 * @file
 * @ingroup radiolink
 * @brief L4 Status: the actual state of the radio, from the Radio PC to WSJT-X.
 *
 * Updated interface (remote/doc/SAD.md Part 2, L4). It takes the place of
 * today's rig state updates (Transceiver::TransceiverState) and of the
 * transmit indicators the program sets for itself. WSJT-X shows and acts
 * on what the Radio PC reports, not on what it asked for (rule 4).
 *
 * The operations that carry these types are
 * RadioLink::Link::statusChanged() and RadioLink::Link::transmitReport().
 */

namespace RadioLink
{
  /**
   * @ingroup radiolink
   * @brief What the Radio PC knows about the accuracy of its clock.
   *
   * After the split the Radio PC's clock is the one clock that slot
   * timing depends on, so its state is reported to the operator.
   */
  enum class ClockState
  {
    unknown,        ///< The Radio PC cannot tell.
    synchronised,   ///< The clock is being kept in step with a time source.
    unsynchronised  ///< The clock is not being kept in step with a time source.
  };

  /**
   * @ingroup radiolink
   * @brief Snapshot of the actual radio state.
   *
   * The meter and tuner fields keep the units of the matching
   * Transceiver::TransceiverState accessors, so the existing display
   * code applies unchanged.
   */
  struct Status
  {
    /**
     * @brief Sequence number of the last rig command (L3) reflected in
     * this snapshot.
     *
     * WSJT-X ignores snapshots older than its latest command, which avoids
     * a control jumping back while an answer is in transit.
     */
    unsigned commandSequence {0};

    /** @brief True while the Radio PC has control of the radio. */
    bool rigOnline {false};

    /**
     * @brief Why the Radio PC has no control of the radio, in words
     * for the operator, for example the error rig control gave. Empty
     * while rigOnline is true.
     */
    QString rigError;

    /** @brief Actual dial frequency in Hz. */
    Radio::Frequency dialFrequency {0};

    /** @brief Mode the Radio PC decodes and encodes in. Modes::ALL when not set. */
    Modes::Mode mode {Modes::ALL};

    /** @brief True while the radio is keyed. */
    bool transmitting {false};

    /** @brief True while a tuning carrier (RadioLink::TuneType::carrier) is on. */
    bool tuning {false};

    /** @brief Signal strength reading, scale of Transceiver::TransceiverState::level(). */
    int signalLevel {0};

    /** @brief Transmit power in mW, as Transceiver::TransceiverState::power(). */
    unsigned powerMw {0};

    /** @brief SWR multiplied by 100, as Transceiver::TransceiverState::swr(). */
    unsigned swrTimes100 {0};

    /** @brief ALC reading, scale of Transceiver::TransceiverState::alc(). */
    qreal alc {0.};

    /** @brief True while the antenna tuner is switched on. */
    bool tunerOn {false};

    /** @brief True while an antenna-tuner tune cycle is in progress. */
    bool tunerTuning {false};

    /** @brief True when the radio can run an antenna-tuner tune cycle. */
    bool tunerTuneCapable {false};

    /** @brief True when the radio's antenna tuner can be switched on and off. */
    bool tunerSwitchCapable {false};

    /** @brief State of the Radio PC clock. */
    ClockState clock {ClockState::unknown};
  };

  /**
   * @ingroup radiolink
   * @brief What a RadioLink::TransmitReport is about.
   */
  enum class TransmitKind
  {
    message,     ///< A transmission asked for with RadioLink::Link::send().
    tuneCarrier  ///< A tuning carrier asked for with RadioLink::Link::tune().
  };

  /**
   * @ingroup radiolink
   * @brief What happened to a transmission.
   */
  enum class TransmitOutcome
  {
    started,    ///< The radio is keyed and the transmission is on the air.
    completed,  ///< The transmission ran to its end.
    refused,    ///< The transmission was not started; see RadioLink::TransmitReport::cause.
    aborted     ///< The transmission was ended early; see RadioLink::TransmitReport::cause.
  };

  /**
   * @ingroup radiolink
   * @brief Why a transmission was refused or aborted.
   *
   * The protective causes act on the Radio PC whether or not the link
   * is up (remote/doc/SAD.md Part 2, rule 7).
   */
  enum class TransmitCause
  {
    none,           ///< Nothing went wrong.
    stopRequested,  ///< WSJT-X asked with RadioLink::Link::stop(), or ended a tuning carrier.
    slotTooLate,    ///< The request arrived too far into its slot.
    highSwr,        ///< The high-SWR stop acted.
    subBandLimit,   ///< The frequency is outside the permitted sub-band.
    txInhibit,      ///< The transmit inhibit at the Radio PC is active.
    tuneTimeLimit,  ///< The time limit for tuning was reached.
    rigFault        ///< The radio or its control connection failed.
  };

  /**
   * @ingroup radiolink
   * @brief Report on one transmission.
   *
   * WSJT-X advances the QSO and offers the log entry on these reports
   * (remote/doc/SAD.md Part 2, rule 4). A transmission normally produces a
   * report with RadioLink::TransmitOutcome::started followed by one
   * with RadioLink::TransmitOutcome::completed. When a send request is
   * replaced after its transmission has begun, a further "started"
   * report carries the new text.
   */
  struct TransmitReport
  {
    /** @brief Whether the report is about a message or a tuning carrier. */
    TransmitKind kind {TransmitKind::message};

    /**
     * @brief The slot of the transmission. Not valid for a tuning
     * carrier, which is not tied to a slot.
     */
    Slot slot;

    /** @brief The message as actually encoded. Empty for a tuning carrier. */
    QString text;

    /** @brief Audio offset above the dial frequency that was used, in Hz. */
    int offsetHz {0};

    /** @brief What happened. */
    TransmitOutcome outcome {TransmitOutcome::refused};

    /** @brief Why, when the outcome is "refused" or "aborted". */
    TransmitCause cause {TransmitCause::none};

    /**
     * @brief True when the transmission, or the change to this text,
     * began after the nominal start within the slot, so the leading
     * part of the signal is missing.
     */
    bool late {false};
  };
}

Q_DECLARE_METATYPE (RadioLink::ClockState);
Q_DECLARE_METATYPE (RadioLink::Status);
Q_DECLARE_METATYPE (RadioLink::TransmitKind);
Q_DECLARE_METATYPE (RadioLink::TransmitOutcome);
Q_DECLARE_METATYPE (RadioLink::TransmitCause);
Q_DECLARE_METATYPE (RadioLink::TransmitReport);

#endif
