#include "SpectrumFeed.hpp"

#include <QCoreApplication>
#include <QMutex>
#include <QMutexLocker>

#include "moc_SpectrumFeed.cpp"

namespace RadioLink
{
  SpectrumFeed * SpectrumFeed::instance ()
  {
    static QMutex mutex;
    static SpectrumFeed * feed {nullptr};
    QMutexLocker lock {&mutex};
    if (!feed)
      {
        // lives as long as the program; whichever thread asks first,
        // it belongs to the main thread
        feed = new SpectrumFeed;
        if (auto * application = QCoreApplication::instance ())
          {
            feed->moveToThread (application->thread ());
          }
      }
    return feed;
  }
}
