#ifndef RADIO_LINK_TRANSCEIVER_HPP__
#define RADIO_LINK_TRANSCEIVER_HPP__

#include <QString>
#include <QMutex>
#include <QWaitCondition>

#include "Transceiver/TransceiverFactory.hpp"
#include "Transceiver/TransceiverBase.hpp"
#include "remote/RadioLink/Link.hpp"

class QThread;

/**
 * @ingroup radiolink
 * @brief The radio of a Radio Node (rig.exe), used by wsjtx.exe as its rig.
 *
 * Selecting the rig "Radio Node (rig.exe)" in Settings makes wsjtx.exe
 * control the radio through the radio link (remote/doc/SAD.md Part 2)
 * instead of through a rig control connection of its own. This class
 * fits the radio link into the place of a local rig: it is a
 * Transceiver that carries its work out with a RadioLink::Link.
 *
 * Carried so far:
 * - the dial frequency, both ways (L3 setFrequency, L4 Status);
 * - the meters and the PTT state the Radio Node reports (L4 Status);
 * - the spectrum rows for the waterfall and the signal meter (L6
 *   Spectrum), passed on to RadioLink::SpectrumFeed;
 * - loss of the link and loss of the radio at the Radio Node, both
 *   reported as a rig failure.
 *
 * Not carried yet: the mode of the radio and a separate transmit
 * frequency (use Split Operation "None").
 *
 * Transmitting. The Radio Node keys the radio itself when it is asked
 * to send a message or a tuning carrier, which the main window does
 * through RadioLink::SpectrumFeed. So a request from rig control to
 * key the radio is only noted here, and a request to unkey it tells
 * the Radio Node to stop whatever it is transmitting.
 *
 * A frequency that wsjtx.exe sets is shown at once. The Radio Node's
 * answer to that command then decides what is shown (rule 4: WSJT-X
 * believes the radio). Status that is older than the latest command
 * is not used for the frequency, so the display does not jump back
 * while the answer is on its way.
 *
 * The link's connection lives in a thread of its own, so that
 * do_start() can wait for the first answer of the Radio Node without
 * running an event loop inside the rig control thread.
 */
class RadioLinkTransceiver final
  : public TransceiverBase
{
  Q_OBJECT

public:
  /** @brief The name of this rig in the list of rigs. */
  static char const * const rig_name;

  /**
   * @brief Add this rig to the list of rigs.
   * @param logger Not used.
   * @param registry The list of rigs.
   * @param id The model number that stands for this rig.
   */
  static void register_transceivers (logger_type * logger, TransceiverFactory::Transceivers * registry, unsigned id);

  /**
   * @brief Make the rig.
   * @param logger Where rig control diagnostics go.
   * @param address Where rig.exe listens, as entered under "Network
   * Server" in Settings; see RadioLink::Client::Client().
   * @param parent Owner of the object.
   */
  explicit RadioLinkTransceiver (logger_type * logger, QString const& address, QObject * parent = nullptr);
  ~RadioLinkTransceiver () override;

protected:
  int do_start () override;
  void do_stop () override;
  void do_frequency (Frequency, MODE, bool no_ignore) override;
  void do_tx_frequency (Frequency, MODE, bool no_ignore) override;
  void do_mode (MODE) override;
  void do_ptt (bool on) override;
  void do_tune (bool on) override;
#if defined (FEATURE_AUTO_ATU)
  void do_set_tuner (bool on) override;
#endif

private:
  void handleStatus (RadioLink::Status const&);
  void handleConnection (RadioLink::ConnectionStatus const&);
  void apply (RadioLink::Status const&);
  void feedSend (RadioLink::SendRequest const&);
  void feedTuneCarrier (bool on);
  void feedTxAttenuation (qreal attenuationDb);
  void feedListeningContext (RadioLink::ListeningContext const&);
  void closeLink ();

  QString address_;
  QThread * linkThread_;
  RadioLink::Link * link_;      // lives in linkThread_
  bool started_;
  unsigned sequence_;           // of the latest command sent to the Radio Node

  // the latest news from the link, written in the link's thread
  QMutex mutable mutex_;
  QWaitCondition news_;
  RadioLink::ConnectionStatus connection_;
  RadioLink::Status status_;
  bool haveStatus_;
};

#endif
