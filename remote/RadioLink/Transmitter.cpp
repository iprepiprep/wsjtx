#include "Transmitter.hpp"

#include <cstring>

#include <QMetaObject>

#include "wsjtx_config.h"
#include "commons.h"
#include "widgets/itoneAndicw.h"
#include "Modulator/Modulator.hpp"
#include "Audio/soundout.h"

#include "moc_Transmitter.cpp"

extern "C" {
  // lib/ft8/genft8.f90 and gen_ft8wave.f90, as declared in widgets/mainwindow.cpp
  void genft8_(char* msg, int* i3, int* n3, char* msgsent, char ft8msgbits[],
               int itone[], fortran_charlen_t, fortran_charlen_t);
  void gen_ft8wave_(int itone[], int* nsym, int* nsps, float* bt, float* fsample, float* f0,
                    float xjunk[], float wave[], int* icmplx, int* nwave);
}

namespace
{
  // The values wsjtx.exe uses for FT8 (MainWindow::guiUpdate () and transmit ()).
  unsigned const sample_rate {48000};
  double const period_s {15.};
  int const symbols {79};
  int const frames_per_symbol {4 * 1920};  // at 48000 Hz
  double const precomputed_waveform {-3.}; // "tone spacing" that makes Modulator play foxcom_.wave
  int const message_length {37};
}

namespace RadioLink
{
  Transmitter::Transmitter (QAudioDeviceInfo const& device, AudioDevice::Channel channel, QObject * parent)
    : QObject {parent}
    , device_ {device}
    , channel_ {channel}
    , modulator_ {new Modulator {sample_rate, period_s}}
    , output_ {new SoundOutput}
    , run_ {0}
    , audioRun_ {0}
  {
    modulator_->moveToThread (&audioThread_);
    output_->moveToThread (&audioThread_);
    connect (&audioThread_, &QThread::finished, modulator_, &QObject::deleteLater);
    connect (&audioThread_, &QThread::finished, output_, &QObject::deleteLater);

    // raised in the audio thread; handed on to the thread of this object
    connect (modulator_, &Modulator::stateChanged, modulator_, [this] (Modulator::ModulatorState state) {
        if (Modulator::Idle != state) return;
        auto const run = audioRun_;
        QMetaObject::invokeMethod (this, [this, run] {Q_EMIT ended (run);}, Qt::QueuedConnection);
      }, Qt::DirectConnection);
    connect (output_, &SoundOutput::error, this, [this] (QString const& message) {
        Q_EMIT note ("audio output: " + message);
      });

    audioThread_.start (QThread::HighPriority);

    auto * const output = output_;
    auto const output_device = device_;
    unsigned const channels = AudioDevice::Mono == channel_ ? 1 : 2;
    QMetaObject::invokeMethod (output, [output, output_device, channels] {
        output->setFormat (output_device, channels, -1); // -1 lets Qt choose the buffer, as wsjtx.exe does
      }, Qt::QueuedConnection);

    icw[0] = 0;                 // no CW identification
  }

  Transmitter::~Transmitter ()
  {
    auto * const modulator = modulator_;
    QMetaObject::invokeMethod (modulator, [modulator] {
        modulator->tune (false);
        modulator->stop ();     // closes the audio stream too
      }, Qt::BlockingQueuedConnection);
    audioThread_.quit ();
    audioThread_.wait ();
  }

  QAudioDeviceInfo Transmitter::findDevice (QString const& name)
  {
    if (!name.isEmpty ())
      {
        for (auto const& device : QAudioDeviceInfo::availableDevices (QAudio::AudioOutput))
          {
            if (device.deviceName () == name) return device;
          }
      }
    return QAudioDeviceInfo {};
  }

  QString Transmitter::encode (QString const& text, int offsetHz)
  {
    // as MainWindow::guiUpdate () of wsjtx.exe under "Calculate Tx tones"
    char message[message_length + 1];
    char sent[message_length + 1];
    std::memset (message, ' ', message_length);
    auto const latin = text.toLatin1 ();
    std::memcpy (message, latin.constData (), qMin (message_length, latin.size ()));
    message[message_length] = 0;
    std::memset (sent, ' ', message_length);
    sent[message_length] = 0;

    int i3 {0};
    int n3 {0};
    char bits[77];
    genft8_ (message, &i3, &n3, sent, bits, const_cast<int *> (itone)
             , fortran_charlen_t (message_length), fortran_charlen_t (message_length));

    int nsym {symbols};
    int nsps {frames_per_symbol};
    float fsample {float (sample_rate)};
    float bt {2.f};
    float f0 {float (offsetHz)};
    int icmplx {0};
    int nwave {nsym * nsps};
    gen_ft8wave_ (const_cast<int *> (itone), &nsym, &nsps, &bt, &fsample, &f0
                  , foxcom_.wave, foxcom_.wave, &icmplx, &nwave);

    sent[message_length] = 0;
    return QString::fromLatin1 (sent).trimmed ();
  }

  int Transmitter::play ()
  {
    auto const run = ++run_;
    auto * const modulator = modulator_;
    auto * const output = output_;
    auto const channel = channel_;
    QMetaObject::invokeMethod (modulator, [this, modulator, output, channel, run] {
        modulator->tune (false);
        if (modulator->isActive ()) modulator->stop (true);
        audioRun_ = run;
        // the frequency is in the waveform already
        modulator->start ("FT8", symbols, frames_per_symbol / 4., 1500., precomputed_waveform
                          , output, channel, true, false, 99., period_s);
      }, Qt::QueuedConnection);
    return run;
  }

  int Transmitter::carrier (int offsetHz)
  {
    auto const run = ++run_;
    itone[0] = 0;               // the carrier is at the frequency given, as for Tune in wsjtx.exe
    auto * const modulator = modulator_;
    auto * const output = output_;
    auto const channel = channel_;
    QMetaObject::invokeMethod (modulator, [this, modulator, output, channel, run, offsetHz] {
        modulator->tune (false);
        if (modulator->isActive ()) modulator->stop (true);
        audioRun_ = run;
        modulator->tune (true);
        modulator->start ("FT8", symbols, frames_per_symbol / 4., offsetHz, precomputed_waveform
                          , output, channel, true, false, 99., period_s);
      }, Qt::QueuedConnection);
    return run;
  }

  void Transmitter::halt ()
  {
    auto * const modulator = modulator_;
    QMetaObject::invokeMethod (modulator, [modulator] {
        modulator->tune (false);
        modulator->stop ();     // closes the audio stream too
      }, Qt::QueuedConnection);
  }

  void Transmitter::setAttenuation (qreal attenuationDb)
  {
    auto * const output = output_;
    auto const attenuation = qBound (0., attenuationDb, 99.);
    QMetaObject::invokeMethod (output, [output, attenuation] {output->setAttenuation (attenuation);}
                               , Qt::QueuedConnection);
  }
}
