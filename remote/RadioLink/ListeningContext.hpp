#ifndef RADIO_LINK_LISTENING_CONTEXT_HPP__
#define RADIO_LINK_LISTENING_CONTEXT_HPP__

#include <QString>
#include <QMetaType>

/**
 * @file
 * @ingroup radiolink
 * @brief L5 Listening context: what WSJT-X is listening for, from WSJT-X to the Radio PC.
 *
 * Updated interface (remote/doc/SAD.md Part 2, L5). It takes the place of
 * the QSO-related decoder parameters the program fills in before each
 * decode today (the `params` block of commons.h). The decoder uses
 * them to dig out weak replies; without them it is less sensitive.
 *
 * The operation that carries this type is
 * RadioLink::Link::setListeningContext().
 */

namespace RadioLink
{
  /**
   * @ingroup radiolink
   * @brief How far the current QSO has progressed.
   *
   * Same states, in the same order, as the QSO state machine counter
   * of today's program, which the decoder receives as `nQSOProgress`.
   * The state follows the message last selected for transmission.
   */
  enum class QsoProgress
  {
    calling = 0,   ///< Calling CQ, or no QSO in progress.
    replying,      ///< Answering a station (message 1, call and grid).
    report,        ///< Sending a signal report (message 2).
    rogerReport,   ///< Sending roger and report (message 3).
    rogers,        ///< Sending the final roger (message 4).
    signoff        ///< Sending 73 (message 5).
  };

  /**
   * @ingroup radiolink
   * @brief What WSJT-X is listening for.
   *
   * WSJT-X owns these values and sends them whenever one changes, and
   * once in every slot besides, so that a Radio Node that has
   * restarted has them again. The Radio PC keeps the latest copy as
   * hints for the decoder and uses it from the next decoder pass on.
   * It never reports them back as state.
   *
   * The fields are the ones today's FT8 decoder takes as `mycall`,
   * `mygrid`, `hiscall`, `hisgrid`, `nQSOProgress`, `nfqso`, `nftx`,
   * `nfa`, `nfb`, `ndepth` and `lft8apon`. Until a context has
   * arrived the Radio PC decodes 200 to 4000 Hz, deep, without
   * a-priori decoding.
   */
  struct ListeningContext
  {
    /** @brief The operator's own callsign. */
    QString myCall;

    /** @brief The operator's own grid locator. */
    QString myGrid;

    /** @brief Callsign of the station being worked or called. Empty when none. */
    QString dxCall;

    /** @brief Grid locator of that station. Empty when not known. */
    QString dxGrid;

    /** @brief Progress of the current QSO. */
    QsoProgress qsoProgress {QsoProgress::calling};

    /**
     * @brief Audio offset above the dial frequency at which WSJT-X
     * receives, in Hz.
     */
    int rxOffsetHz {0};

    /**
     * @brief Audio offset above the dial frequency at which WSJT-X
     * transmits, in Hz. Replies to the operator's own calls are
     * expected there.
     */
    int txOffsetHz {0};

    /**
     * @brief The lowest audio offset to decode at, in Hz: the start
     * of the waterfall of WSJT-X.
     */
    int decodeLowHz {200};

    /**
     * @brief The highest audio offset to decode at, in Hz: the end of
     * the decode range set on the waterfall of WSJT-X.
     */
    int decodeHighHz {4000};

    /**
     * @brief How hard the decoder tries: 1 (fast), 2 (normal) or 3
     * (deep), the setting of the Decode menu of WSJT-X.
     */
    int decodeDepth {3};

    /**
     * @brief Whether the decoder may use the calls and the progress
     * of the QSO to dig out weak messages ("Enable AP" in the Decode
     * menu of WSJT-X).
     */
    bool aPriori {false};

    /** @brief True when every member is the same. */
    bool operator == (ListeningContext const& other) const
    {
      return myCall == other.myCall && myGrid == other.myGrid && dxCall == other.dxCall
        && dxGrid == other.dxGrid && qsoProgress == other.qsoProgress
        && rxOffsetHz == other.rxOffsetHz && txOffsetHz == other.txOffsetHz
        && decodeLowHz == other.decodeLowHz && decodeHighHz == other.decodeHighHz
        && decodeDepth == other.decodeDepth && aPriori == other.aPriori;
    }
    bool operator != (ListeningContext const& other) const {return !(*this == other);}
  };
}

Q_DECLARE_METATYPE (RadioLink::QsoProgress);
Q_DECLARE_METATYPE (RadioLink::ListeningContext);

#endif
