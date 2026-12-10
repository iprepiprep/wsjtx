#ifndef RADIO_LINK_CLIENT_HPP__
#define RADIO_LINK_CLIENT_HPP__

#include <QString>
#include <QElapsedTimer>

#include "Link.hpp"

class QWebSocket;
class QTimer;

namespace RadioLink
{
  /**
   * @ingroup radiolink
   * @brief The radio link client: the radio link as wsjtx.exe uses it,
   * carried over a connection to rig.exe.
   *
   * It implements RadioLink::Link by writing each operation on the
   * connection described in Wire.hpp and by turning what arrives into
   * the signals of the link.
   *
   * Carried so far: setFrequency(), statusChanged() and the
   * connection operations. The other operations towards the radio
   * have no effect yet.
   *
   * The link watch sends a ping every few seconds. The time to the
   * answer is reported as RadioLink::ConnectionStatus::roundTripMs.
   * When no answer arrives for a while, the connection is treated as
   * lost.
   *
   * After a loss the client connects again by itself until close() is
   * called.
   *
   * All of its members must be used from the thread the object lives
   * in. The connection is created by open(), so the object may be
   * moved to another thread between its construction and open().
   */
  class Client final
    : public Link
  {
    Q_OBJECT

  public:
    /**
     * @brief Make a client for one Radio Node.
     * @param address Where rig.exe listens: "host", "host:port",
     * ":port" or empty. The host defaults to this PC and the port to
     * RadioLink::Wire::defaultPort.
     * @param parent Owner of the object.
     */
    explicit Client (QString const& address, QObject * parent = nullptr);
    ~Client () override;

  public Q_SLOTS:
    void send (RadioLink::SendRequest const& request) override;
    void stop () override;
    void tune (RadioLink::TuneType type, bool on, unsigned sequenceNumber) override;
    void setFrequency (Radio::Frequency dialFrequency, unsigned sequenceNumber) override;
    void setMode (Modes::Mode mode, unsigned sequenceNumber) override;
    void setTuner (bool on, unsigned sequenceNumber) override;
    void setTxAttenuation (qreal attenuationDb, unsigned sequenceNumber) override;
    void setListeningContext (RadioLink::ListeningContext const& context) override;
    void open () override;
    void close () override;

  private:
    void connectNow ();
    void handleSocketConnected ();
    void handleSocketClosed ();
    void handleText (QString const& text);
    void handlePong (quint64 elapsedMs);
    void watch ();
    void lost (QString const& reason);
    void change (ConnectionState state, QString const& reason = QString {});
    void notCarried (char const * operation);

    QString address_;             // as given
    QString target_;              // host:port of the current attempt, for messages
    QWebSocket * socket_;
    QTimer * retryTimer_;
    QTimer * watchTimer_;
    QElapsedTimer sinceAnswer_;
    QString lostReason_;          // why the client itself gave the connection up
    bool wanted_;                 // between open() and close()
    ConnectionStatus connection_;
  };
}

#endif
