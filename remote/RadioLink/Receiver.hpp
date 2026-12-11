#ifndef RADIO_LINK_RECEIVER_HPP__
#define RADIO_LINK_RECEIVER_HPP__

#include <QObject>
#include <QString>
#include <QAudioDeviceInfo>

#include "Audio/AudioDevice.hpp"
#include "Spectrum.hpp"

class QTimer;
class SoundInput;
class Detector;

namespace RadioLink
{
  /**
   * @ingroup radiolink
   * @brief The receive audio of the Radio Node: takes the audio of the
   * radio from a sound card of the Radio PC and turns it into spectrum
   * rows for the waterfall (L6) with the receive level.
   *
   * It uses what wsjtx.exe uses for a local radio: SoundInput and
   * Detector collect the audio in the shared buffer `dec_data`, and the
   * Fortran routine `symspec` computes the spectrum. The audio itself
   * stays on the Radio PC.
   *
   * The mode is not carried by the radio link yet, so the receiver
   * works with the values of FT8: 15 s slots and one row every 0.288 s.
   *
   * When the sound card cannot be opened, or fails, the receiver says
   * so with note() and tries again every few seconds.
   */
  class Receiver final
    : public QObject
  {
    Q_OBJECT

  public:
    /**
     * @brief Make the receiver for one audio input.
     * @param device The audio input. A null device means there is none:
     * the receiver then does nothing.
     * @param channel Which channel of the device to use.
     * @param parent Owner of the object.
     */
    Receiver (QAudioDeviceInfo const& device, AudioDevice::Channel channel, QObject * parent = nullptr);
    ~Receiver () override;

    /**
     * @brief Find an audio input of this PC by name.
     * @param name The name as wsjtx.exe saves it ("SoundInName").
     * @return The device, or a null device when there is none of that name.
     */
    static QAudioDeviceInfo findDevice (QString const& name);

  public Q_SLOTS:
    /** @brief Start taking audio. */
    void start ();

    /** @brief Stop taking audio. */
    void stop ();

  Q_SIGNALS:
    /** @brief A row of spectrum data, with the receive level, is ready. */
    void row (RadioLink::SpectrumRow const& row) const;

    /**
     * @brief Something happened that belongs in the log of rig.exe.
     * @param line One line of text.
     */
    void note (QString const& line) const;

  private:
    void open ();
    void handleFrames (qint64 frames);
    void handleError (QString const& message);

    QAudioDeviceInfo device_;
    AudioDevice::Channel channel_;
    SoundInput * input_;
    Detector * detector_;
    QTimer * retryTimer_;
    bool wanted_;                 // between start() and stop()
    bool receiving_;              // a first block of audio has arrived
  };
}

#endif
