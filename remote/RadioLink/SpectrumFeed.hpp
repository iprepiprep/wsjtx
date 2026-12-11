#ifndef RADIO_LINK_SPECTRUM_FEED_HPP__
#define RADIO_LINK_SPECTRUM_FEED_HPP__

#include <QObject>

#include "Spectrum.hpp"

namespace RadioLink
{
  /**
   * @ingroup radiolink
   * @brief Where wsjtx.exe picks up the spectrum rows of the Radio Node.
   *
   * The radio link is held by the rig "Radio Node (rig.exe)", which
   * lives with rig control in a thread of its own and is reached
   * through the Transceiver interface. That interface has no place for
   * waterfall data, so the rig passes every row (L6) to this one
   * object, and the main window listens to it.
   *
   * The object belongs to the main thread. row() may be connected to
   * and raised from any thread.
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

  private:
    SpectrumFeed () = default;
  };
}

#endif
