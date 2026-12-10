#ifndef RADIO_LINK_LINK_HPP__
#define RADIO_LINK_LINK_HPP__

#include <QObject>
#include <QMetaType>

#include "Radio.hpp"
#include "models/Modes.hpp"
#include "Slot.hpp"
#include "Receive.hpp"
#include "Send.hpp"
#include "RigCommands.hpp"
#include "Status.hpp"
#include "ListeningContext.hpp"
#include "Spectrum.hpp"
#include "Connection.hpp"

/**
 * @defgroup radiolink Radio link
 * @brief The interface between WSJT-X (wsjtx.exe) on the Operator PC and
 * the Radio Node (rig.exe) on the Radio PC.
 *
 * Described in remote/doc/SAD.md, Part 2 ("Split"). The two halves are two
 * programs. WSJT-X, wsjtx.exe, keeps the Qt UI, the QSO logic, the log and
 * the reporting. The Radio Node, rig.exe, keeps decoding, encoding,
 * audio, slot timing, keying and rig control. Audio never crosses
 * the link; messages do.
 *
 * The operations are declared in RadioLink::Link. Their payload types
 * are declared one header per interface:
 *
 * | ID | Interface         | Direction      | Status  | Header               |
 * |----|-------------------|----------------|---------|----------------------|
 * | L1 | Receive           | Radio PC to WSJT-X | updated | Receive.hpp          |
 * | L2 | Send, Stop        | WSJT-X to Radio PC | new     | Send.hpp             |
 * | L3 | Rig commands      | WSJT-X to Radio PC | updated | RigCommands.hpp      |
 * | L4 | Status            | Radio PC to WSJT-X | updated | Status.hpp           |
 * | L5 | Listening context | WSJT-X to Radio PC | updated | ListeningContext.hpp |
 * | L6 | Spectrum          | Radio PC to WSJT-X | updated | Spectrum.hpp         |
 * | L7 | Connection        | both           | new     | Connection.hpp       |
 *
 * "Updated" means the interface exists inside today's program in
 * another form; each header names what it takes the place of.
 * RadioLink::Slot (Slot.hpp) is shared by L1, L2, L4 and L6.
 */

/**
 * @file
 * @ingroup radiolink
 * @brief The radio link contract: every operation that crosses
 * between WSJT-X and the Radio Node.
 */

namespace RadioLink
{
  /**
   * @ingroup radiolink
   * @brief The radio link, as WSJT-X sees the Radio Node.
   *
   * The same contract is used at both ends and in both arrangements
   * (remote/doc/SAD.md Part 2, rule 9):
   *
   * - In rig.exe on the Radio PC, the Radio Node implements it on top
   *   of the decoder, the modulator, the transmit sequencer and rig
   *   control. The link service hands the operations of the connected
   *   WSJT-X to it.
   * - In wsjtx.exe on the Operator PC, the radio link client implements
   *   it by carrying each operation over the internet.
   * - With both halves on one PC the contract is the same. Whether
   *   wsjtx.exe then holds the Radio Node's implementation itself or
   *   talks to a rig.exe beside it is open (remote/doc/SAD.md Part 2, open
   *   decision 5).
   *
   * Like Transceiver, the operations are Qt slots and signals so that
   * they can cross a thread boundary. Call
   * RadioLink::registerMetaTypes() before making a queued connection.
   *
   * Operations towards the radio are slots; operations towards WSJT-X are
   * signals. While the link is not connected, slots have no effect on
   * the other end and no signal other than connectionChanged() is
   * emitted.
   */
  class Link
    : public QObject
  {
    Q_OBJECT

  protected:
    /** @brief Only implementations construct a link. */
    explicit Link (QObject * parent = nullptr) : QObject {parent} {}

  public:
    ~Link () override = default;

    /**
     * @name L1 Receive (updated)
     * Decoded messages, from the Radio PC to WSJT-X. Types: Receive.hpp.
     * @{
     */
  Q_SIGNALS:
    /**
     * @brief A message was decoded.
     *
     * Emitted once per decoded message, as soon as the decoder finds
     * it, so the sequencer can act before the pass is over.
     * @param message The decoded message and the slot it was received in.
     */
    void received (RadioLink::DecodedMessage const& message) const;

    /**
     * @brief A decoder pass over a slot has finished.
     * @param pass The slot, whether this was its last pass, and the
     * number of messages decoded in it so far.
     */
    void passFinished (RadioLink::DecodePassFinished const& pass) const;
    /** @} */

    /**
     * @name L2 Send (new)
     * A message to transmit, from WSJT-X to the Radio PC. Types: Send.hpp.
     * @{
     */
  public Q_SLOTS:
    /**
     * @brief Ask for one transmission in one named slot.
     *
     * The Radio PC encodes the message, waits for the slot, keys the
     * radio and transmits. A second request for the same slot replaces
     * the first. What happened comes back through transmitReport().
     * @param request The message, its audio offset and its slot.
     * @see RadioLink::SendRequest for the full rules.
     */
    virtual void send (RadioLink::SendRequest const& request) = 0;

    /**
     * @brief Stop transmitting now.
     *
     * Ends the transmission or tuning carrier in progress and drops
     * every send request not yet carried out, as Halt Tx does today.
     */
    virtual void stop () = 0;
    /** @} */

    /**
     * @name L3 Rig commands (updated)
     * Commands for the radio, from WSJT-X to the Radio PC. Types:
     * RigCommands.hpp. Each command carries a sequence number that
     * RadioLink::Status::commandSequence returns once the command is
     * reflected in the reported state.
     * @{
     */
  public Q_SLOTS:
    /**
     * @brief Start or end tuning.
     * @param type A tuning carrier, or a tune cycle of the radio's
     * antenna tuner.
     * @param on True to start. False ends a tuning carrier early; it
     * has no effect on an antenna-tuner cycle, which the radio ends
     * itself.
     * @param sequenceNumber Returned in RadioLink::Status::commandSequence.
     */
    virtual void tune (RadioLink::TuneType type, bool on, unsigned sequenceNumber) = 0;

    /**
     * @brief Set the dial frequency.
     * @param dialFrequency Dial frequency in Hz.
     * @param sequenceNumber Returned in RadioLink::Status::commandSequence.
     */
    virtual void setFrequency (Radio::Frequency dialFrequency, unsigned sequenceNumber) = 0;

    /**
     * @brief Set the mode the Radio PC decodes and encodes in.
     *
     * The mode also fixes the slot length. Modes with sub-modes or a
     * selectable period need further parameters that this interface
     * does not carry yet.
     * @param mode The mode, for example Modes::FT8.
     * @param sequenceNumber Returned in RadioLink::Status::commandSequence.
     */
    virtual void setMode (Modes::Mode mode, unsigned sequenceNumber) = 0;

    /**
     * @brief Switch the radio's antenna tuner on or off.
     * @param on True to switch it on, false to bypass it.
     * @param sequenceNumber Returned in RadioLink::Status::commandSequence.
     */
    virtual void setTuner (bool on, unsigned sequenceNumber) = 0;

    /**
     * @brief Set the transmit power level.
     *
     * The level is given as today's Pwr control gives it: attenuation
     * below full level.
     * @param attenuationDb Attenuation in dB, 0 for full level.
     * @param sequenceNumber Returned in RadioLink::Status::commandSequence.
     */
    virtual void setTxAttenuation (qreal attenuationDb, unsigned sequenceNumber) = 0;
    /** @} */

    /**
     * @name L4 Status (updated)
     * The actual state of the radio, from the Radio PC to WSJT-X. Types:
     * Status.hpp.
     * @{
     */
  Q_SIGNALS:
    /**
     * @brief The actual state of the radio changed.
     *
     * Also emitted once after the link becomes connected, so WSJT-X starts
     * from the actual state.
     * @param status Snapshot of the radio state.
     */
    void statusChanged (RadioLink::Status const& status) const;

    /**
     * @brief A transmission started, completed, was refused or was aborted.
     * @param report What was transmitted, in which slot, and what happened.
     */
    void transmitReport (RadioLink::TransmitReport const& report) const;
    /** @} */

    /**
     * @name L5 Listening context (updated)
     * What WSJT-X is listening for, from WSJT-X to the Radio PC. Types:
     * ListeningContext.hpp.
     * @{
     */
  public Q_SLOTS:
    /**
     * @brief Tell the Radio PC what WSJT-X is listening for.
     *
     * The Radio PC uses the latest context from the next decoder pass
     * on. WSJT-X sends it whenever a value changes, and again after the
     * Radio Node has restarted.
     * @param context Own call and grid, DX call and grid, QSO progress
     * and the receive and transmit offsets.
     */
    virtual void setListeningContext (RadioLink::ListeningContext const& context) = 0;
    /** @} */

    /**
     * @name L6 Spectrum (updated)
     * Data for the waterfall, from the Radio PC to WSJT-X. Types:
     * Spectrum.hpp.
     * @{
     */
  Q_SIGNALS:
    /**
     * @brief A row of spectrum data is available.
     *
     * Display data: rows may be thinned or missing on a slow link.
     * @param row The spectrum row and the receive level over the same
     * block of audio.
     */
    void spectrum (RadioLink::SpectrumRow const& row) const;
    /** @} */

    /**
     * @name L7 Connection (new)
     * Connect, authenticate and watch the link. Types: Connection.hpp.
     * @{
     */
  public Q_SLOTS:
    /**
     * @brief Connect to the other end and keep the connection up.
     *
     * After a loss the link reconnects by itself until close() is
     * called. Where to connect and how to authenticate are settings of
     * the implementation. With both halves on one PC the link is
     * connected at once.
     */
    virtual void open () = 0;

    /** @brief Disconnect and stop reconnecting. */
    virtual void close () = 0;

  Q_SIGNALS:
    /**
     * @brief The connection state, the peer or the measured round trip
     * changed.
     * @param status The new connection state and what the link watch knows.
     */
    void connectionChanged (RadioLink::ConnectionStatus const& status) const;
    /** @} */
  };

  /**
   * @ingroup radiolink
   * @brief Register the payload types of the radio link with the Qt
   * meta-type system.
   *
   * Call once before making a queued connection to a RadioLink::Link
   * signal or slot, which is needed when the two sides of the
   * connection live in different threads.
   */
  inline void registerMetaTypes ()
  {
    qRegisterMetaType<RadioLink::Slot> ("RadioLink::Slot");
    qRegisterMetaType<RadioLink::DecodedMessage> ("RadioLink::DecodedMessage");
    qRegisterMetaType<RadioLink::DecodePassFinished> ("RadioLink::DecodePassFinished");
    qRegisterMetaType<RadioLink::SendRequest> ("RadioLink::SendRequest");
    qRegisterMetaType<RadioLink::TuneType> ("RadioLink::TuneType");
    qRegisterMetaType<RadioLink::ClockState> ("RadioLink::ClockState");
    qRegisterMetaType<RadioLink::Status> ("RadioLink::Status");
    qRegisterMetaType<RadioLink::TransmitKind> ("RadioLink::TransmitKind");
    qRegisterMetaType<RadioLink::TransmitOutcome> ("RadioLink::TransmitOutcome");
    qRegisterMetaType<RadioLink::TransmitCause> ("RadioLink::TransmitCause");
    qRegisterMetaType<RadioLink::TransmitReport> ("RadioLink::TransmitReport");
    qRegisterMetaType<RadioLink::QsoProgress> ("RadioLink::QsoProgress");
    qRegisterMetaType<RadioLink::ListeningContext> ("RadioLink::ListeningContext");
    qRegisterMetaType<RadioLink::SpectrumRow> ("RadioLink::SpectrumRow");
    qRegisterMetaType<RadioLink::ConnectionState> ("RadioLink::ConnectionState");
    qRegisterMetaType<RadioLink::ConnectionStatus> ("RadioLink::ConnectionStatus");
  }
}

#endif
