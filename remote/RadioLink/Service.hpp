#ifndef RADIO_LINK_SERVICE_HPP__
#define RADIO_LINK_SERVICE_HPP__

#include <QObject>
#include <QString>
#include <QHash>
#include <QList>
#include <QPair>
#include <QHostAddress>

#include "Link.hpp"

class QWebSocketServer;
class QWebSocket;
class QJsonObject;

namespace RadioLink
{
  /**
   * @ingroup radiolink
   * @brief The link service: the end of the radio link's connection
   * that rig.exe listens on.
   *
   * It accepts connections from wsjtx.exe, hands the operations that
   * arrive to a RadioLink::Link (the Radio Node) and writes what the
   * Radio Node reports to every connection. The messages are
   * described in Wire.hpp.
   *
   * Each connection counts its own rig commands. The service gives
   * every command a number of its own before handing it on, and
   * translates the number in a status back, so that each connection
   * is told which of its own commands the status reflects.
   *
   * Not built yet: authentication and encryption (remote/doc/SAD.md Part 2,
   * rule 8), and a limit of one wsjtx.exe at a time (open decision 3).
   * Every connection is served and may command the radio.
   */
  class Service final
    : public QObject
  {
    Q_OBJECT

  public:
    /**
     * @brief Make the service for one Radio Node.
     * @param node Carries the operations out. It must outlive the service.
     * @param nodeInstance Told to every connection; see
     * RadioLink::ConnectionStatus::nodeInstance.
     * @param parent Owner of the object.
     */
    Service (Link * node, quint64 nodeInstance, QObject * parent = nullptr);
    ~Service () override;

    /**
     * @brief Start accepting connections.
     * @param address The address of this PC to listen on.
     * @param port The TCP port to listen on.
     * @return False when listening is not possible; see errorString().
     */
    bool listen (QHostAddress const& address, quint16 port);

    /** @brief Why listen() failed, in words. */
    QString errorString () const;

  Q_SIGNALS:
    /**
     * @brief Something happened that belongs in the log of rig.exe.
     * @param line One line of text.
     */
    void note (QString const& line) const;

  private:
    struct Peer
    {
      QString name;                              // address:port, for the log
      QList<QPair<unsigned, unsigned>> pending;  // commands not yet reflected: (our number, the peer's number)
      unsigned reflected {0};                    // the peer's number of its last command reflected
    };

    void handleNewConnection ();
    void handleText (QWebSocket *, QString const& text);
    void handleClosed (QWebSocket *);
    void handleStatus (Status const&);
    void handleSpectrum (SpectrumRow const&);
    void sendStatus (QWebSocket *, Peer const&);
    void sendToAll (QString const& text);
    void refuse (QWebSocket *, Peer const&, QString const& why);

    Link * node_;
    quint64 nodeInstance_;
    QWebSocketServer * server_;
    QHash<QWebSocket *, Peer> peers_;
    unsigned sequence_;         // our number of the latest command handed to the node
    Status status_;             // the latest from the node; its commandSequence is in our numbers
  };
}

#endif
