#ifndef RADIO_LINK_NODE_HPP__
#define RADIO_LINK_NODE_HPP__

#include <QString>
#include <QList>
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
   * (with a decoder) received() and passFinished(). The other
   * operations towards the radio have no effect yet. The Radio Node
   * does not key the radio yet.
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
     * @param parent Owner of the object.
     */
    Node (TransceiverFactory * factory, TransceiverFactory::ParameterPack const& rig
          , Receiver * receiver = nullptr, Decoder * decoder = nullptr, QObject * parent = nullptr);
    ~Node () override;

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

    TransceiverFactory * factory_;
    TransceiverFactory::ParameterPack rigParameters_;
    Receiver * receiver_;         // null when there is no receive audio
    Decoder * decoder_;           // null when nothing is decoded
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
