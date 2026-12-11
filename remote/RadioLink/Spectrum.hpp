#ifndef RADIO_LINK_SPECTRUM_HPP__
#define RADIO_LINK_SPECTRUM_HPP__

#include <QVector>
#include <QMetaType>

#include "Slot.hpp"

/**
 * @file
 * @ingroup radiolink
 * @brief L6 Spectrum: data for the waterfall, from the Radio PC to WSJT-X.
 *
 * Updated interface (remote/doc/SAD.md Part 2, L6). It takes the place of
 * today's waterfall feed, the call to WideGraph::dataSink2() made for
 * every block of received audio. The Qt waterfall is drawn from audio
 * that the Operator PC no longer has, so the spectrum is computed on
 * the Radio PC and sent.
 *
 * This is display data. Nothing depends on a row arriving, and the
 * Radio PC thins the stream when the link is slow (rule 6).
 *
 * The operation that carries this type is RadioLink::Link::spectrum().
 */

namespace RadioLink
{
  /**
   * @ingroup radiolink
   * @brief One row of spectrum data, with the receive level measured
   * over the same block of audio.
   *
   * The fields correspond to the arguments of today's
   * WideGraph::dataSink2(): `s`, `df3`, `ihsym` and `pdB`.
   *
   * The Radio PC may thin the stream in two ways, both visible in the
   * row itself: by sending fewer rows, in which case halfSymbol skips
   * values, and by sending fewer, wider bins, in which case binHz is
   * larger.
   */
  struct SpectrumRow
  {
    /** @brief The slot the row belongs to. */
    Slot slot;

    /**
     * @brief Position of the row within the slot, counted in spectrum
     * steps from the start of the slot (today's `ihsym`).
     */
    int halfSymbol {0};

    /** @brief Width of one bin in Hz (today's `df3`). */
    float binHz {0.f};

    /**
     * @brief Spectrum values, one per bin, from 0 Hz upward, in the
     * units of the `s` array today's waterfall feed delivers.
     */
    QVector<float> bins;

    /**
     * @brief Receive audio level in dB over the same block (today's
     * `pdB`), shown by the signal meter.
     */
    float rxLevelDb {0.f};

    /**
     * @brief Highest audio sample of the same block in dB (today's
     * `pxmax`), which the signal meter shows as its peak mark.
     */
    float rxPeakDb {0.f};
  };
}

Q_DECLARE_METATYPE (RadioLink::SpectrumRow);

#endif
