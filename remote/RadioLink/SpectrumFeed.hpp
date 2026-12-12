#ifndef RADIO_LINK_SPECTRUM_FEED_HPP__
#define RADIO_LINK_SPECTRUM_FEED_HPP__

#include <QObject>

#include "Spectrum.hpp"
#include "Receive.hpp"
#include "Send.hpp"
#include "Status.hpp"
#include "ListeningContext.hpp"

namespace RadioLink
{
  /**
   * @ingroup radiolink
   * @brief Where wsjtx.exe picks up the spectrum rows and the decoded
   * messages of the Radio Node, and where it hands in what is to be
   * transmitted.
   *
   * The radio link is held by the rig "Radio Node (rig.exe)", which
   * lives with rig control in a thread of its own and is reached
   * through the Transceiver interface. That interface has no place for
   * waterfall data or decoded messages, so the rig passes every row
   * (L6) and every message and finished pass (L1) to this one object,
   * and the main window listens to it. In the other direction the
   * main window raises send(), tuneCarrier() and txAttenuation(), and
   * the rig passes them to the Radio Node (L2 and L3).
   *
   * The object belongs to the main thread. Its signals may be
   * connected to and raised from any thread.
   */
  class SpectrumFeed final
    : public QObject
  {
    Q_OBJECT

  public:
    /** @brief The one feed of the program. */
    static SpectrumFeed * instance ();

  Q_SIGNALS:
    /** @brief A row of spectrum data arrived from the Radio Node. */
    void row (RadioLink::SpectrumRow const& row) const;

    /** @brief A decoded message arrived from the Radio Node. */
    void received (RadioLink::DecodedMessage const& message) const;

    /** @brief The Radio Node finished a decoder pass. */
    void passFinished (RadioLink::DecodePassFinished const& pass) const;

    /** @brief The Radio Node reports on a transmission. */
    void transmitReport (RadioLink::TransmitReport const& report) const;

    /** @brief The main window asks for one transmission in one slot. */
    void send (RadioLink::SendRequest const& request) const;

    /** @brief The main window starts or ends a tuning carrier. */
    void tuneCarrier (bool on) const;

    /** @brief The main window sets the transmit level (the Pwr control). */
    void txAttenuation (qreal attenuationDb) const;

    /** @brief The main window says what it listens for. */
    void listeningContext (RadioLink::ListeningContext const& context) const;

  private:
    SpectrumFeed () = default;
  };
}

#endif
