#ifndef RADIO_LINK_NODE_HPP__
#define RADIO_LINK_NODE_HPP__

#include <QString>
#include <QList>
#include <QPair>
#include <QThread>
#include <QMetaObject>

#include "Link.hpp"
#include "Transceiver/Transceiver.hpp"
#include "Transceiver/TransceiverFactory.hpp"

class QTimer;

namespace RadioLink
{
  class Receiver;
  class Decoder;
  class Transmitter;

  /**
   * @ingroup radiolink
   * @brief What protects the radio at the Radio PC, see RadioLink::Node.
   */
  struct Protection
  {
    /** @brief A frequency range in Hz, both ends included. */
    using Range = QPair<Radio::Frequency, Radio::Frequency>;

    /**
     * @brief The high-SWR stop acts above this SWR, multiplied by 100
     * as RadioLink::Status::swrTimes100. 0: there is no high-SWR stop.
     */
    unsigned swrLimitTimes100 {250};

    /**
     * @brief The sub-band limit: where the signal may be. Empty:
     * there is no limit.
     */
    QList<Range> txRanges;

    /** @brief The transmit inhibit is on for as long as rig.exe runs. */
    bool inhibit {false};

    /**
     * @brief The transmit inhibit is on while this file exists. It is
     * looked for once a second. Empty: there is no such file.
     */
    QString inhibitFile;
  };

  /**
   * @ingroup radiolink
   * @brief The Radio Node: the radio link as rig.exe carries it out,
   * next to the radio.
   *
   * It implements RadioLink::Link on top of the rig control that
   * wsjtx.exe uses for a local radio (Transceiver and its factory), so
   * every radio that wsjtx.exe can control can be controlled here.
   *
   * Carried out so far: setFrequency(), statusChanged(), tuning with
   * the antenna tuner and, when a receiver is given, spectrum() and
   * (with a decoder) received() and passFinished(). With a transmitter
   * also send(), stop(), tuning with a carrier and
   * setTxAttenuation(); what happens to a transmission is told with
   * transmitReport(). The other
   * operations towards the radio have no effect yet.
   *
   * Transmitting. The Radio Node keys the radio only for a send
   * request or a tuning carrier, and unkeys it by itself:
   * - a message is refused when its slot is more than three quarters
   *   gone, when the radio is not under control or when there is no
   *   audio output;
   * - the audio of a message ends 13.2 s into its slot, where the
   *   signal of FT8 ends, and the radio is unkeyed 0.2 s later;
   * - a tuning carrier ends after 30 s, and when the last wsjtx.exe
   *   disconnects;
   * - when control of the radio is lost the audio stops.
   * Protection (RadioLink::Protection, remote/doc/SAD.md Part 2,
   * rule 7), which acts here whether or not a wsjtx.exe is connected:
   * - the transmit inhibit: while it is on nothing is transmitted,
   *   and what is on the air is ended;
   * - the sub-band limit: nothing is transmitted unless the signal
   *   lies inside one of the permitted ranges, and a transmission is
   *   ended when the radio is moved out of them;
   * - the high-SWR stop: a message is ended when the radio reports an
   *   SWR above the limit. A tuning carrier is left alone, because
   *   tuning is done while the SWR is still high; it has its time limit.
   *
   * open() takes control of the radio and close() gives it up. When
   * the radio cannot be reached, or control of it is lost, the status
   * says so (RadioLink::Status::rigOnline and
   * RadioLink::Status::rigError) and the Radio Node tries again every
   * few seconds, with or without a connected wsjtx.exe.
   *
   * The sequence number of a command is passed to rig control and
   * comes back with the state that reflects the command; it is
   * reported unchanged as RadioLink::Status::commandSequence.
   */
  class Node final
    : public Link
  {
    Q_OBJECT

  public:
    /**
     * @brief Make a Radio Node for one radio.
     * @param factory Makes the rig control object. It must outlive the node.
     * @param rig Which radio, and how it is connected: the radio
     * settings of wsjtx.exe.
     * @param receiver The receive audio of the radio, or null when
     * there is none. Its spectrum rows are given out as spectrum(). It
     * runs between open() and close() and must outlive the node.
     * @param decoder The decoder for that audio, or null when there is
     * none. Its messages are given out as received() and
     * passFinished(). It needs a receiver, runs between open() and
     * close() and must outlive the node.
     * @param transmitter The transmit audio, or null when there is
     * none: every transmission is then refused. It must outlive the node.
     * @param parent Owner of the object.
     */
    Node (TransceiverFactory * factory, TransceiverFactory::ParameterPack const& rig
          , Receiver * receiver = nullptr, Decoder * decoder = nullptr
          , Transmitter * transmitter = nullptr, QObject * parent = nullptr);
    ~Node () override;

    /**
     * @brief Set what protects the radio. To be called before open().
     * Without it there is a high-SWR stop at 2.5 and nothing else.
     */
    void setProtection (Protection const& protection) {protection_ = protection;}

    /**
     * @brief Set the mode the radio is put into, as the setting
     * "Mode" of wsjtx.exe does for a local radio: it is asked for when
     * control of the radio is gained and with every frequency. To be
     * called before open(). Transceiver::UNK, which is how it starts:
     * the mode of the radio is left alone.
     */
    void setRigMode (Transceiver::MODE mode) {rigMode_ = mode;}

    /** @brief The latest status, as last given by statusChanged(). */
    Status const& status () const {return status_;}

    /** @brief See RadioLink::ConnectionStatus::nodeInstance. */
    quint64 instance () const {return instance_;}

  public Q_SLOTS:
    void send (RadioLink::SendRequest const& request) override;
    void stop () override;
    void tune (RadioLink::TuneType type, bool on, unsigned sequenceNumber) override;
    void setFrequency (Radio::Frequency dialFrequency, unsigned sequenceNumber) override;
    void setMode (Modes::Mode mode, unsigned sequenceNumber) override;
    void setTuner (bool on, unsigned sequenceNumber) override;
    void setTxAttenuation (qreal attenuationDb, unsigned sequenceNumber) override;
    void setListeningContext (RadioLink::ListeningContext const& context) override;
    void open () override;
    void close () override;

  Q_SIGNALS:
    /**
     * @brief Something happened that belongs in the log of rig.exe.
     * @param line One line of text.
     */
    void note (QString const& line) const;

    /**
     * @name To rig control
     * Rig control runs in a thread of its own, so it is reached with
     * signals. Not for use from outside.
     * @{
     */
    void startRig (unsigned sequenceNumber);
    void setRig (Transceiver::TransceiverState const& state, unsigned sequenceNumber);
    /** @} */

  private:
    void openRig ();
    void closeRig ();
    void handleRigUpdate (Transceiver::TransceiverState const& state, unsigned sequenceNumber);
    void handleRigFailure (QString const& reason);
    void notCarriedOut (char const * operation);
    bool answerWithoutRig (unsigned sequenceNumber); // true when there is no control of the radio

    // transmitting
    enum class Tx {idle, message, carrier};
    // empty when the radio can be keyed for a signal at this audio offset; otherwise why not
    QString cannotTransmit (int offsetHz, TransmitCause * cause) const;
    bool inhibited () const;
    bool inPermittedRange (Radio::Frequency dialFrequency, int offsetHz) const;
    void watchInhibit ();
    void refuse (TransmitReport report, TransmitCause cause, QString const& why);
    void key (bool on);
    void proceed ();                                // the next step of starting a transmission
    void endTransmission (TransmitOutcome outcome, TransmitCause cause);
    void report (TransmitOutcome outcome, TransmitCause cause, bool late = false);

    TransceiverFactory * factory_;
    TransceiverFactory::ParameterPack rigParameters_;
    Receiver * receiver_;         // null when there is no receive audio
    Decoder * decoder_;           // null when nothing is decoded
    Transmitter * transmitter_;   // null when nothing can be transmitted
    Tx tx_;                       // what is being transmitted
    bool txKeyed_;                // the radio was keyed for it
    bool txAudio_;                // its audio was started
    int txRun_;                   // the transmitter's number of its audio
    TransmitReport txReport_;     // what is reported about it
    int lastOffsetHz_;            // of the latest message, used for a tuning carrier
    QTimer * txStartTimer_;       // to the next step of starting
    QTimer * txLimitTimer_;       // to the latest end
    QTimer * txTailTimer_;        // from the end of the audio to unkeying
    Protection protection_;
    Transceiver::MODE rigMode_;   // what the radio is put into; UNK: left alone
    QTimer * inhibitTimer_;       // looks for the transmit inhibit
    bool inhibitSeen_;            // what was last said about it in the log
    quint64 instance_;
    QThread rigThread_;
    QTimer * retryTimer_;
    Transceiver * rig_;           // rig control, lives in rigThread_; null while there is none
    QList<QMetaObject::Connection> rigConnections_;
    bool wanted_;                 // between open() and close()
    unsigned lastSequence_;       // of the latest command received
    Transceiver::TransceiverState wanted_state_; // what the radio is asked to be
    Status status_;
  };
}

#endif
