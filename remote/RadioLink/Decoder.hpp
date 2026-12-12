#ifndef RADIO_LINK_DECODER_HPP__
#define RADIO_LINK_DECODER_HPP__

#include <QObject>
#include <QString>
#include <QDir>
#include <QSharedMemory>

#include "Receive.hpp"
#include "Spectrum.hpp"
#include "ListeningContext.hpp"

class QProcess;
class QTimer;

namespace RadioLink
{
  /**
   * @ingroup radiolink
   * @brief The decoder of the Radio Node: turns the receive audio that
   * RadioLink::Receiver collects into decoded messages (L1).
   *
   * It uses what wsjtx.exe uses for a local radio: the program `jt9`,
   * which must be beside rig.exe, is started once and is handed the
   * audio of the shared buffer `dec_data` through shared memory. Its
   * output lines are read and given out as RadioLink::DecodedMessage
   * and RadioLink::DecodePassFinished.
   *
   * As wsjtx.exe does for FT8, a slot is decoded in three passes: at
   * half-symbols 41, 47 and 50 (11.8 s, 13.5 s and 14.4 s into the
   * slot). A pass that falls due while the one before it still runs is
   * left out.
   *
   * The mode is not carried by the radio link yet, so the decoder
   * works in FT8. What wsjtx.exe listens for comes with setContext()
   * (L5): the calls and the progress of the QSO for a-priori
   * decoding, the receive offset, which is decoded first, the decode
   * range and the depth. Until one has come the decoder works with
   * the values a RadioLink::ListeningContext starts with. As
   * wsjtx.exe does, a-priori decoding is kept to CQ messages unless a
   * message was transmitted in the last 5 minutes (transmitted()).
   *
   * handleRow() must be called in the thread of the receiver, right
   * after the receiver has computed the row, because the decoder takes
   * the audio from the same shared buffer.
   */
  class Decoder final
    : public QObject
  {
    Q_OBJECT

  public:
    /**
     * @brief Make the decoder.
     * @param instanceName Names this rig.exe among others on the same
     * PC. It is the key of the shared memory.
     * @param dataDir Where `jt9` keeps its own files. Made when missing.
     * @param tempDir Where `jt9` writes its temporary files. Made when missing.
     * @param parent Owner of the object.
     */
    Decoder (QString const& instanceName, QDir const& dataDir, QDir const& tempDir, QObject * parent = nullptr);
    ~Decoder () override;

  public Q_SLOTS:
    /** @brief Start `jt9` and decode from now on. */
    void start ();

    /** @brief Stop decoding and end `jt9`. */
    void stop ();

    /**
     * @brief Take what wsjtx.exe listens for. Used from the next pass on.
     * @param context The context. A decode range that makes no sense
     * is replaced by 200 to 4000 Hz.
     */
    void setContext (RadioLink::ListeningContext const& context);

    /** @brief A message has gone on the air just now. */
    void transmitted ();

    /**
     * @brief The receiver has computed a row: start a pass when one is due.
     * @param row The row; its slot and its position in the slot are used.
     */
    void handleRow (RadioLink::SpectrumRow const& row);

  Q_SIGNALS:
    /** @brief A message was decoded. */
    void received (RadioLink::DecodedMessage const& message) const;

    /** @brief A pass over a slot has finished. */
    void passFinished (RadioLink::DecodePassFinished const& pass) const;

    /**
     * @brief Something happened that belongs in the log of rig.exe.
     * @param line One line of text.
     */
    void note (QString const& line) const;

  private:
    bool prepareMemory ();
    void launch ();
    void startPass (Slot const& slot, int halfSymbol);
    void endPass ();
    void readOutput ();
    void handleLine (QByteArray const& line);
    void handleFinished ();
    void setIpc (int halfSymbol, int start, int done);

    QString key_;
    QDir dataDir_;
    QDir tempDir_;
    QSharedMemory memory_;
    QProcess * process_;
    QTimer * restartTimer_;
    bool wanted_;                 // between start() and stop()
    bool busy_;                   // a pass is running
    Slot passSlot_;               // the slot of the pass that runs, or ran last
    int passHalfSymbol_;          // and how much of the slot it covers
    int decodedInSlot_;           // messages found in passSlot_ so far
    ListeningContext context_;    // what wsjtx.exe listens for
    qint64 lastTransmitMs_;       // when a message last went on the air; 0: never
  };
}

#endif
