#ifndef RADIO_LINK_SPECTRUM_FEED_HPP__
#define RADIO_LINK_SPECTRUM_FEED_HPP__

#include <QObject>

#include "Spectrum.hpp"
#include "Receive.hpp"

namespace RadioLink
{
  /**
   * @ingroup radiolink
   * @brief Where wsjtx.exe picks up the spectrum rows and the decoded
   * messages of the Radio Node.
   *
   * The radio link is held by the rig "Radio Node (rig.exe)", which
   * lives with rig control in a thread of its own and is reached
   * through the Transceiver interface. That interface has no place for
   * waterfall data or decoded messages, so the rig passes every row
   * (L6) and every message and finished pass (L1) to this one object,
   * and the main window listens to it.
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

  private:
    SpectrumFeed () = default;
  };
}

#endif
