// SPDX-FileCopyrightText: 2026 DrZoid
// SPDX-License-Identifier: MIT

// @file gdma_frame_writer.h
// @brief Fast whole-frame drawing for the GDMA backend
//
// draw_pixels() places each pixel on its own: a coordinate transform, then one read-modify-write of a 16-bit word per
// bit plane, in the order of the source image, which the panel layout scatters across the DMA buffers. For a whole
// frame this writer does the same work in the order of the buffers instead:
//
//  - a map, built once per geometry and rotation, gives the source pixel of each DMA slot (row, column, upper or
//    lower half), so no transform runs per frame;
//  - both halves of a column are known together: each word is read and written once per bit plane (not twice), two
//    columns at a time, plane after plane, from the start of the buffer to its end;
//  - the bit planes of a pixel come from a 256-entry table that spreads the bits of a corrected value into bytes.
//
// The words it writes are the ones draw_pixels() writes, bit for bit, control bits included (test/host). Platform-free
// (no ESP-IDF), so that the host test runs it.

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

#include "hub75_types.h"
#include "../../color/color_convert.h"

namespace hub75 {

namespace frame_writer_detail {

// Bit i of a byte value moved to bit 0 of byte i: the planes of a corrected value
constexpr std::array<uint64_t, 256> make_spread() {
  std::array<uint64_t, 256> table{};
  for (int value = 0; value < 256; value++) {
    uint64_t spread = 0;
    for (int bit = 0; bit < 8; bit++)
      spread |= uint64_t((value >> bit) & 1) << (8 * bit);
    table[value] = spread;
  }
  return table;
}

inline constexpr std::array<uint64_t, 256> SPREAD = make_spread();

}  // namespace frame_writer_detail

class GdmaFrameWriter {
 public:
  // Where a pixel lands in the DMA buffers: its column (word) in each bit plane, its row buffer, and which half of
  // the panel (R2/G2/B2 bits rather than R1/G1/B1).
  struct Slot {
    uint16_t column, row;
    bool is_lower;
  };

  // Deepest bit planes served: one byte of a spread value per plane
  static constexpr int MAX_BIT_DEPTH = 8;

  // The Slot of the pixel (x, y) as draw_pixels() finds it: by its shortcut when nothing is rotated or remapped
  // (`identity`), by the full transform otherwise (transform(x, y) -> PlatformDma::TransformedCoords).
  template <typename Transform>
  static Slot slot_of(uint16_t x, uint16_t y, bool identity, uint16_t num_rows, Transform transform) {
    if (identity)
      return y < num_rows ? Slot{x, y, false} : Slot{x, uint16_t(y - num_rows), true};
    const auto coords = transform(x, y);
    return {coords.x, coords.row, coords.is_lower};
  }

  // Builds the map for a frame of width x height pixels; slot_of(x, y) returns the Slot of a pixel, as draw_pixels()
  // computes it. False (and nothing served) when this writer cannot serve the geometry: then draw_pixels() keeps
  // its own way.
  template <typename SlotOf>
  bool build(Hub75Rotation rotation, uint16_t width, uint16_t height, uint16_t num_rows, uint16_t dma_width,
             int bit_depth, SlotOf slot_of) {
    ready_ = false;
    known_ = true;  // tried for this geometry, served or not: not tried again at every frame
    rotation_ = rotation;
    width_ = width;
    height_ = height;
    bit_depth_ = bit_depth;
    if (bit_depth < 1 || bit_depth > MAX_BIT_DEPTH || num_rows == 0 || dma_width == 0 ||
        size_t(width) * height >= NONE)
      return false;
    map_.assign(size_t(num_rows) * dma_width * 2, NONE);
    for (uint16_t y = 0; y < height; y++) {
      for (uint16_t x = 0; x < width; x++) {
        const Slot slot = slot_of(x, y);
        if (slot.row >= num_rows || slot.column >= dma_width)
          continue;
        // A later pixel on the same slot replaces an earlier one, as in draw_pixels()
        map_[(size_t(slot.row) * dma_width + slot.column) * 2 + (slot.is_lower ? 1 : 0)] = uint16_t(y * width + x);
      }
    }
    planes_.assign(size_t(MAX_BIT_DEPTH) * dma_width, 0);
    masks_.assign(dma_width, 0);
    num_rows_ = num_rows;
    dma_width_ = dma_width;
    ready_ = true;
    return true;
  }

  // Whether build() was called for a frame of that size, rotation and depth (whether it serves it or not)
  bool knows(Hub75Rotation rotation, uint16_t width, uint16_t height, int bit_depth) const {
    return known_ && rotation == rotation_ && width == width_ && height == height_ && bit_depth == bit_depth_;
  }

  // Whether the map serves a frame of that size, rotation and depth
  bool serves(Hub75Rotation rotation, uint16_t width, uint16_t height, int bit_depth) const {
    return ready_ && knows(rotation, width, height, bit_depth);
  }

  // Writes a whole frame (width_ x height_ pixels of `buffer`) into the row buffers: rows[r].data holds bit_depth
  // planes of dma_width 16-bit words. The R1/G1/B1 bits (0-2) and R2/G2/B2 bits (3-5) of each word take the frame's
  // corrected colours (lut); every other bit stays as it is, and so does a half no pixel maps to.
  template <typename RowBuffer>
  void write(RowBuffer *rows, const uint8_t *buffer, Hub75PixelFormat format, Hub75ColorOrder color_order,
             bool big_endian, const uint16_t *lut) {
    using frame_writer_detail::SPREAD;
    const size_t plane_stride = size_t(dma_width_) * 2;
    const uint16_t *slot = map_.data();
    for (uint16_t row = 0; row < num_rows_; row++) {
      // The row's columns: the six colour bits of each plane, one byte per plane and column
      for (uint16_t column = 0; column < dma_width_; column++, slot += 2) {
        uint64_t bits = 0;
        uint8_t mask = 0;
        for (int half = 0; half < 2; half++) {
          const uint16_t pixel = slot[half];
          if (pixel == NONE)
            continue;
          uint8_t r8 = 0, g8 = 0, b8 = 0;
          extract_rgb888_from_format(buffer, pixel, format, color_order, big_endian, r8, g8, b8);
          const int shift = 3 * half;
          bits |= (SPREAD[lut[r8] & 0xFF] | SPREAD[lut[g8] & 0xFF] << 1 | SPREAD[lut[b8] & 0xFF] << 2) << shift;
          mask |= uint8_t(0x07 << shift);
        }
        masks_[column] = mask;
        for (int bit = 0; bit < bit_depth_; bit++)
          planes_[size_t(bit) * dma_width_ + column] = uint8_t(bits >> (8 * bit));
      }
      // Each plane from its start to its end, two words at a time
      uint8_t *base = rows[row].data;
      for (int bit = 0; bit < bit_depth_; bit++) {
        uint8_t *plane = base + bit * plane_stride;
        const uint8_t *values = &planes_[size_t(bit) * dma_width_];
        uint16_t column = 0;
        for (; column + 1 < dma_width_; column += 2) {
          uint32_t words;
          std::memcpy(&words, plane + column * 2, sizeof(words));
          const uint32_t mask = uint32_t(masks_[column]) | uint32_t(masks_[column + 1]) << 16;
          const uint32_t value = uint32_t(values[column]) | uint32_t(values[column + 1]) << 16;
          words = (words & ~mask) | (value & mask);
          std::memcpy(plane + column * 2, &words, sizeof(words));
        }
        if (column < dma_width_) {
          uint16_t word;
          std::memcpy(&word, plane + column * 2, sizeof(word));
          word = uint16_t((word & ~masks_[column]) | (values[column] & masks_[column]));
          std::memcpy(plane + column * 2, &word, sizeof(word));
        }
      }
    }
  }

 private:
  static constexpr uint16_t NONE = 0xFFFF;  // A slot no pixel maps to

  bool known_{false}, ready_{false};
  Hub75Rotation rotation_{Hub75Rotation::ROTATE_0};
  uint16_t width_{0}, height_{0}, num_rows_{0}, dma_width_{0};
  int bit_depth_{0};
  std::vector<uint16_t> map_;     // [row][column][half]: the source pixel, NONE if none
  std::vector<uint8_t> planes_;   // [plane][column]: the six colour bits of the current row
  std::vector<uint8_t> masks_;    // [column]: the colour bits a pixel owns in the current row
};

}  // namespace hub75
