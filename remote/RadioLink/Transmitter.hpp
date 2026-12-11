#ifndef RADIO_LINK_TRANSMITTER_HPP__
#define RADIO_LINK_TRANSMITTER_HPP__

#include <QObject>
#include <QString>
#include <QThread>
#include <QAudioDeviceInfo>

#include "Audio/AudioDevice.hpp"

class Modulator;
class SoundOutput;

namespace RadioLink
{
  /**
   * @ingroup radiolink
   * @brief The transmit audio of the Radio Node: encodes a message and
   * plays it to a sound card of the Radio PC (L2).
   *
   * It uses what wsjtx.exe uses for a local radio: the Fortran routines
   * that encode an FT8 message and compute its waveform, and Modulator
   * with SoundOutput, which play it at the right moment of the slot. As
   * in wsjtx.exe the two live in a thread of their own, so that the
   * audio is not held up by other work.
   *
   * The transmitter only makes audio. Keying the radio, the time
   * limits and the reports belong to RadioLink::Node.
   *
   * Only FT8 is encoded: the mode is not carried by the radio link yet.
   */
  class Transmitter final
    : public QObject
  {
    Q_OBJECT

  public:
    /**
     * @brief Make the transmitter for one audio output.
     * @param device The audio output. A null device means there is
     * none: nothing can be transmitted then.
     * @param channel Which channel of the device to use.
     * @param parent Owner of the object.
     */
    Transmitter (QAudioDeviceInfo const& device, AudioDevice::Channel channel, QObject * parent = nullptr);
    ~Transmitter () override;

    /**
     * @brief Find an audio output of this PC by name.
     * @param name The name as wsjtx.exe saves it ("SoundOutName").
     * @return The device, or a null device when there is none of that name.
     */
    static QAudioDeviceInfo findDevice (QString const& name);

    /** @brief True when there is an audio output to play to. */
    bool hasDevice () const {return !device_.isNull ();}

    /**
     * @brief Encode a message and compute its waveform.
     *
     * May be called while a message is being played: the audio then
     * goes on with the new message from where it is in the slot, as
     * wsjtx.exe does when the message changes during a transmission.
     * @param text The message.
     * @param offsetHz Audio offset of the signal, in Hz.
     * @return The message as encoded, which can differ from @p text
     * (a message that does not fit is cut, for example).
     */
    QString encode (QString const& text, int offsetHz);

    /**
     * @brief Play the message encoded last, at its place in the slot.
     *
     * The audio starts 0.5 s into the slot. Called later than that it
     * starts at once, at the position the slot has reached.
     * @return The number of this run, which ended() gives back.
     */
    int play ();

    /**
     * @brief Play a steady carrier until halt().
     * @param offsetHz Audio frequency of the carrier, in Hz.
     * @return The number of this run, which ended() gives back.
     */
    int carrier (int offsetHz);

    /** @brief End the audio now. */
    void halt ();

    /**
     * @brief Set the level of the audio.
     * @param attenuationDb Attenuation below full level in dB, 0 or more.
     */
    void setAttenuation (qreal attenuationDb);

  Q_SIGNALS:
    /**
     * @brief The audio of a run has ended: the message ran to its end,
     * or halt() was called.
     * @param run The number play() or carrier() returned.
     */
    void ended (int run) const;

    /**
     * @brief Something happened that belongs in the log of rig.exe.
     * @param line One line of text.
     */
    void note (QString const& line) const;

  private:
    QAudioDeviceInfo device_;
    AudioDevice::Channel channel_;
    QThread audioThread_;
    Modulator * modulator_;       // lives in audioThread_
    SoundOutput * output_;        // lives in audioThread_
    int run_;                     // the number of the latest run
    int audioRun_;                // the run the modulator works on; only used in audioThread_
  };
}

#endif
