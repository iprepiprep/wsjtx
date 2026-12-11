#include "Receiver.hpp"

#include <algorithm>

#include <QTimer>
#include <QDateTime>

#include "commons.h"
#include "Audio/soundin.h"
#include "Detector/Detector.hpp"

#include "moc_Receiver.cpp"

extern "C" {
  // lib/symspec.f90, as declared in widgets/mainwindow.cpp
  void symspec_(struct dec_data *, int* k, int* nsps, int* ingain,
                bool* bLowSidelobes, int* minw, float* px, float s[], float* df3,
                int* nhsym, int* npts8, float *m_pxmax, int* npct);
}

extern dec_data_t dec_data;

namespace
{
  // The values wsjtx.exe uses for FT8; see the class description.
  unsigned const sample_rate {12000};      // of the audio the spectrum is computed from
  unsigned const down_sample_factor {4};   // the sound card runs at 48000 Hz
  int const samples_per_symbol {6912};     // a row is computed every half of this
  quint32 const period_ms {15000};

  int const retry_interval_ms {5000};      // between attempts to open the sound card
}

namespace RadioLink
{
  Receiver::Receiver (QAudioDeviceInfo const& device, AudioDevice::Channel channel, QObject * parent)
    : QObject {parent}
    , device_ {device}
    , channel_ {channel}
    , input_ {new SoundInput {this}}
    , detector_ {new Detector {sample_rate, period_ms / 1000., down_sample_factor, this}}
    , retryTimer_ {new QTimer {this}}
    , wanted_ {false}
    , receiving_ {false}
  {
    detector_->setBlockSize (samples_per_symbol / 2);
    connect (detector_, &Detector::framesWritten, this, &Receiver::handleFrames);
    connect (input_, &SoundInput::error, this, &Receiver::handleError);

    retryTimer_->setSingleShot (true);
    retryTimer_->setInterval (retry_interval_ms);
    connect (retryTimer_, &QTimer::timeout, this, &Receiver::open);
  }

  Receiver::~Receiver ()
  {
    stop ();
  }

  QAudioDeviceInfo Receiver::findDevice (QString const& name)
  {
    if (!name.isEmpty ())
      {
        for (auto const& device : QAudioDeviceInfo::availableDevices (QAudio::AudioInput))
          {
            if (device.deviceName () == name) return device;
          }
      }
    return QAudioDeviceInfo {};
  }

  void Receiver::start ()
  {
    wanted_ = true;
    open ();
  }

  void Receiver::stop ()
  {
    wanted_ = false;
    retryTimer_->stop ();
    input_->stop ();
    receiving_ = false;
  }

  void Receiver::open ()
  {
    if (!wanted_ || device_.isNull ()) return;
    receiving_ = false;
    // -1 lets Qt choose the size of the buffer, as wsjtx.exe does by default
    input_->start (device_, -1, detector_, down_sample_factor, channel_);
  }

  void Receiver::handleError (QString const& message)
  {
    Q_EMIT note ("audio input: " + message);
    input_->stop ();
    receiving_ = false;
    if (wanted_) retryTimer_->start ();
  }

  void Receiver::handleFrames (qint64 frames)
  {
    static float s[NSMAX];
    int k (frames);
    int nsps {samples_per_symbol};
    int in_gain {0};
    bool low_sidelobes {true};
    int smoothing {0};            // only for the averaged spectrum, which is not sent
    int npct {0};
    float px {0.f};
    float px_max {0.f};
    float df3 {0.f};
    static int ihsym {0};         // symspec counts on in it from call to call
    int npts8 {0};

    dec_data.params.ndiskdat = 0;
    symspec_ (&dec_data, &k, &nsps, &in_gain, &low_sidelobes, &smoothing, &px, s
              , &df3, &ihsym, &npts8, &px_max, &npct);
    if (ihsym <= 0 || df3 <= 0.f) return;

    if (!receiving_)
      {
        receiving_ = true;
        Q_EMIT note ("audio input: receiving");
      }

    SpectrumRow result;
    result.slot.periodMs = period_ms;
    auto const now = QDateTime::currentMSecsSinceEpoch ();
    result.slot.startMs = now - now % qint64 (period_ms);
    result.halfSymbol = ihsym;
    result.binHz = df3;
    result.rxLevelDb = px;
    result.rxPeakDb = px_max;
    // symspec fills the bins up to 5000 Hz
    auto const count = qMin (int (NSMAX), qRound (5000.f / df3));
    result.bins.resize (count);
    std::copy (s, s + count, result.bins.begin ());
    Q_EMIT row (result);
  }
}
