#include "Receiver.hpp"

#include <algorithm>

#include <QTimer>
#include <QDateTime>
#include <QFile>
#include <QtEndian>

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
  int const watch_interval_ms {2000};      // between looks at whether audio still arrives
  int const silence_limit_ms {4000};       // no audio for this long: the sound card is opened again
  int const file_interval_ms {50};         // between pieces of a recording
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
    , watchTimer_ {new QTimer {this}}
    , fileTimer_ {new QTimer {this}}
    , filePosition_ {-1}
  {
    watchTimer_->setInterval (watch_interval_ms);
    connect (watchTimer_, &QTimer::timeout, this, &Receiver::watch);
    fileTimer_->setInterval (file_interval_ms);
    connect (fileTimer_, &QTimer::timeout, this, &Receiver::playFile);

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
    watchTimer_->stop ();
    fileTimer_->stop ();
    input_->stop ();
    receiving_ = false;
  }

  bool Receiver::setAudioFile (QString const& path, QString * why)
  {
    QFile file {path};
    if (!file.open (QIODevice::ReadOnly))
      {
        *why = file.errorString ();
        return false;
      }
    auto const content = file.readAll ();
    auto const * bytes = reinterpret_cast<uchar const *> (content.constData ());
    if (content.size () < 12 || !content.startsWith ("RIFF") || content.mid (8, 4) != "WAVE")
      {
        *why = "not a WAV file";
        return false;
      }
    bool format_ok {false};
    for (qint64 at = 12; at + 8 <= content.size (); )
      {
        auto const id = content.mid (at, 4);
        qint64 const size {qFromLittleEndian<quint32> (bytes + at + 4)};
        auto const body = at + 8;
        if ("fmt " == id && size >= 16 && body + 16 <= content.size ())
          {
            format_ok = 1 == qFromLittleEndian<quint16> (bytes + body)          // PCM
              && 1 == qFromLittleEndian<quint16> (bytes + body + 2)             // one channel
              && sample_rate == qFromLittleEndian<quint32> (bytes + body + 4)
              && 16 == qFromLittleEndian<quint16> (bytes + body + 14);
          }
        else if ("data" == id)
          {
            if (!format_ok) break;
            auto const count = qMin (size, content.size () - body) / 2;
            QVector<qint16> audio (static_cast<int> (count));
            for (int i = 0; i < audio.size (); ++i)
              {
                audio[i] = qFromLittleEndian<qint16> (bytes + body + 2 * i);
              }
            fileAudio_ = audio;
            return true;
          }
        at = body + size + (size & 1);
      }
    *why = "not a WAV file of 12000 Hz, 16 bit, one channel";
    return false;
  }

  void Receiver::playFile ()
  {
    // Hand on what a sound card would have delivered since the last
    // call: the part of the recording that belongs to this stretch of
    // the slot, each sample repeated to reach the sound card rate.
    auto const now = QDateTime::currentMSecsSinceEpoch ();
    auto const target = (now % qint64 (period_ms)) * (sample_rate * down_sample_factor) / 1000;
    if (filePosition_ < 0 || target < filePosition_)
      {
        // the first call starts where the slot is; a new slot starts at its beginning
        filePosition_ = filePosition_ < 0 ? target : 0;
      }
    QVector<qint16> frames (static_cast<int> (target - filePosition_));
    for (int i = 0; i < frames.size (); ++i)
      {
        auto const index = (filePosition_ + i) / down_sample_factor;
        frames[i] = index < fileAudio_.size () ? fileAudio_[static_cast<int> (index)] : qint16 (0);
      }
    filePosition_ = target;
    if (!frames.isEmpty ())
      {
        detector_->write (reinterpret_cast<char const *> (frames.constData ()), 2 * qint64 (frames.size ()));
      }
  }

  void Receiver::open ()
  {
    if (!wanted_) return;
    if (!fileAudio_.isEmpty ())
      {
        receiving_ = false;
        filePosition_ = -1;
        if (detector_->initialize (QIODevice::WriteOnly, AudioDevice::Mono)) fileTimer_->start ();
        return;
      }
    if (device_.isNull ()) return;
    receiving_ = false;
    sinceFrames_.start ();
    watchTimer_->start ();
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

  void Receiver::watch ()
  {
    // A sound card can stop delivering audio without an error that
    // reaches handleError() (the console then shows a line of Qt such
    // as "QAudioInput: failed to setup block"). Open it again.
    if (!wanted_ || retryTimer_->isActive () || sinceFrames_.elapsed () < silence_limit_ms) return;
    Q_EMIT note (QString {"audio input: no audio for %1 s, opening it again"}.arg (sinceFrames_.elapsed () / 1000));
    input_->stop ();
    open ();
  }

  void Receiver::handleFrames (qint64 frames)
  {
    sinceFrames_.restart ();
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
