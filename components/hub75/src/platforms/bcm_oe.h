// SPDX-FileCopyrightText: 2025 Stuart Parmenter
// SPDX-License-Identifier: MIT

// @file bcm_oe.h
// @brief OE weighting of the bit planes that are sent only once (HUB75_LSB_OE_WEIGHTING)

#pragma once

#include <algorithm>

namespace hub75 {

/**
 * @brief How much shorter the OE window of a bit plane's buffer must be (right shift of its lit pixels)
 *
 * For the backends that repeat whole buffers (GDMA, I2S). Bits 0..transition are sent once, like bit transition+1, so
 * they are all lit for as long and count as much. Halving the lit time at each step down gives them back their weights.
 *
 * A panel shows what was latched at the end of the previous buffer: while the buffer of bit b is shifted in, bit b-1 is
 * lit (and, for bit 0, the MSB of the previous row, whose address this buffer carries). The OE window of a buffer
 * therefore weights the bit before it. The buffers concerned, 1..transition+1, are all sent once.
 *
 * @param buffer_bit Bit plane held by the buffer
 * @param bit_depth Number of bit planes
 * @param transition lsbMsbTransitionBit
 * @return Right shift to apply to the buffer's lit pixels (0: full window)
 */
constexpr int lsb_oe_shift(int buffer_bit, int bit_depth, int transition) {
  const int lit_bit = (buffer_bit == 0) ? bit_depth - 1 : buffer_bit - 1;
  const int full_bit = std::min(transition + 1, bit_depth - 1);  // the lowest bit lit for a whole window
  return (lit_bit < full_bit) ? full_bit - lit_bit : 0;
}

/**
 * @brief Lit pixels of a bit plane's buffer, weighted by lsb_oe_shift()
 *
 * The latch blanking trims the window at both ends. Trim before the shift: trimmed after it, only the full windows
 * would lose light, and the low bits would weigh too much.
 *
 * Round to nearest: rounded down, the lowest bits are never lit at low brightness (4 pixels >> 3 = 0). A brighter value
 * is still never darker, as the rounded halves of n add up to n at most. This needs the trim above.
 *
 * @param display_pixels Lit pixels of a full window, before the latch blanking
 * @param dma_width Pixels in a buffer
 * @param latch_blanking Pixels blanked at the start of the buffer and before the LAT pixel
 * @return Lit pixels for this buffer
 */
constexpr int weight_oe_window(int display_pixels, int buffer_bit, int bit_depth, int transition, int dma_width,
                               int latch_blanking) {
  const int full = std::min(display_pixels, std::max(0, dma_width - 1 - (2 * latch_blanking)));
  const int shift = lsb_oe_shift(buffer_bit, bit_depth, transition);
  return (full + ((1 << shift) >> 1)) >> shift;
}

}  // namespace hub75
