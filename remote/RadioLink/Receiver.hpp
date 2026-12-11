#ifndef RADIO_LINK_RECEIVER_HPP__
#define RADIO_LINK_RECEIVER_HPP__

#include <QObject>
#include <QString>
#include <QVector>
#include <QElapsedTimer>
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
   * so with note() and tries again every few seconds. It does the same
   * when the sound card stops delivering audio without reporting an
   * error.
   *
   * For trying things out without a radio, the audio can come from a
   * recording instead (setAudioFile()). The recording is then played
   * once in every slot, from the start of the slot.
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

    /**
     * @brief Take the audio from a recording in place of the audio input.
     *
     * Call before start().
     * @param path A WAV file as wsjtx.exe saves them: 12000 Hz, 16 bit,
     * one channel, holding one slot.
     * @param why Receives what is wrong when the file cannot be used.
     * @return False when the file cannot be used; the receiver is then
     * unchanged.
     */
    bool setAudioFile (QString const& path, QString * why);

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
    void playFile ();
    void watch ();

    QAudioDeviceInfo device_;
    AudioDevice::Channel channel_;
    SoundInput * input_;
    Detector * detector_;
    QTimer * retryTimer_;
    bool wanted_;                 // between start() and stop()
    bool receiving_;              // a first block of audio has arrived
    QTimer * watchTimer_;         // looks for a sound card that went silent
    QElapsedTimer sinceFrames_;   // since the last block of audio, or since the sound card was opened
    QVector<qint16> fileAudio_;   // the recording of setAudioFile(), empty when there is none
    QTimer * fileTimer_;          // paces the recording
    qint64 filePosition_;         // frames of this slot handed on so far, at the sound card rate; -1 before the first
  };
}

#endif
