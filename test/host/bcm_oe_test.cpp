// Host test of HUB75_LSB_OE_WEIGHTING (platforms/bcm_oe.h): a model of a panel (shift register, latch, OE) receives the
// buffers in the order of the DMA descriptors and counts how long each value is lit. With the weighting, a value must
// be lit in proportion to its binary value, a brighter one never less than a darker one; without it, the levels lost
// are counted, for comparison. Run: make check.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <set>
#include <vector>

#include "color/color_lut.h"
#include "platforms/bcm_oe.h"

using namespace hub75;

namespace {

struct Setup {
  int bit_depth, transition, dma_width, brightness;  // brightness: after remap_brightness(), 1 to 255
};

// The pixel clocks a buffer is lit for, as set_brightness_oe_internal() computes them (latch_blanking 1).
int window(const Setup &s, int bit, bool weighted) {
  const int max_pixels = s.dma_width - 1;
  int display_pixels = (max_pixels * s.brightness) >> 8;
  const int min_bit_for_display = std::max(0, s.bit_depth - 1 - (s.brightness >> 4));
  if (display_pixels == 0 && bit >= min_bit_for_display)
    display_pixels = 1;
  display_pixels = std::min(display_pixels, max_pixels - 1);
  return weighted ? display_pixels >> lsb_oe_shift(bit, s.bit_depth, s.transition) : display_pixels;
}

// The pixel clocks each bit of a pixel is lit for in a refresh. Two rows, so that the MSB of one is lit while the
// buffer of bit 0 of the other is shifted in, as on a panel; the rows must get the same light.
std::vector<int> light_per_bit(const Setup &s, bool weighted) {
  constexpr int kRows = 2;
  std::vector<int> lit[kRows] = {std::vector<int>(s.bit_depth), std::vector<int>(s.bit_depth)};
  int latched_row = kRows - 1, latched_bit = s.bit_depth - 1;  // the end of the previous refresh
  for (int row = 0; row < kRows; row++) {
    for (int bit = 0; bit < s.bit_depth; bit++) {
      const int address = bit == 0 ? (row + kRows - 1) % kRows : row;  // initialize_buffer_internal()
      const int sends = bit <= s.transition ? 1 : 1 << (bit - s.transition - 1);
      for (int i = 0; i < sends; i++) {
        if (address != latched_row) {
          std::printf("FAIL: row %d lit with the data of row %d\n", address, latched_row);
          std::exit(1);
        }
        lit[address][latched_bit] += window(s, bit, weighted);
        latched_row = row;
        latched_bit = bit;
      }
    }
  }
  if (lit[0] != lit[1]) {
    std::printf("FAIL: the rows do not get the same light\n");
    std::exit(1);
  }
  return lit[0];
}

int light(const std::vector<int> &per_bit, int value) {
  int total = 0;
  for (size_t bit = 0; bit < per_bit.size(); bit++)
    total += (value >> bit & 1) * per_bit[bit];
  return total;
}

template<int Depth> std::set<int> levels(const std::vector<int> &per_bit) {
  std::set<int> seen;
  for (const uint16_t value : generate_cie1931_lut<Depth>())
    seen.insert(light(per_bit, value));
  return seen;
}

int failures = 0, cases = 0;

template<int Depth> void check_depth() {
  for (int transition = 0; transition < Depth; transition++) {
    for (const int width : {32, 64, 128, 192, 384, 512}) {
      // From the floor of remap_brightness(): 4 pixels lit
      for (int brightness = (4 * 256 + width - 2) / (width - 1); brightness <= 255; brightness++) {
        const Setup s{Depth, transition, width, brightness};
        const std::vector<int> per_bit = light_per_bit(s, true);
        cases++;
        const int full = window(s, 0, true);  // a whole window: what lights the MSB of the previous row
        const int full_bit = std::min(transition + 1, Depth - 1);
        for (int bit = 0; bit < Depth; bit++) {
          const double ideal = std::ldexp(double(full), bit - full_bit);
          if (std::fabs(per_bit[bit] - ideal) >= 1.0) {  // less than a pixel clock lost to the rounding
            std::printf("FAIL: depth %d transition %d width %d brightness %d: bit %d lit %d, not %.2f\n", Depth,
                        transition, width, brightness, bit, per_bit[bit], ideal);
            failures++;
          }
        }
        for (int value = 1; value < 1 << Depth; value++) {
          if (light(per_bit, value) < light(per_bit, value - 1)) {
            std::printf("FAIL: depth %d transition %d width %d brightness %d: %d darker than %d\n", Depth, transition,
                        width, brightness, value, value - 1);
            failures++;
            break;
          }
        }
      }
    }
  }
}

}  // namespace

int main() {
  check_depth<6>();
  check_depth<8>();
  check_depth<10>();
  std::printf("%d setups, %d failures\n", cases, failures);

  // Six 64x32 panels in a chain, 16 MHz, 60 Hz asked: lsbMsbTransitionBit is 2
  // (the driver's adjust_lut_for_bcm() then keeps 33 of the 35 plain levels)
  std::printf("8 bits, CIE 1931, 384 pixels, lsbMsbTransitionBit=2: distinct levels of the 256 values\n");
  for (const int brightness : {17, 47, 92, 153, 255}) {
    const Setup s{8, 2, 384, brightness};
    const std::vector<int> plain = light_per_bit(s, false), weighted = light_per_bit(s, true);
    std::printf("  brightness %3d: %zu, weighted %zu; light of 255: %.1f %%\n", brightness, levels<8>(plain).size(),
                levels<8>(weighted).size(), 100.0 * light(weighted, 255) / light(plain, 255));
  }
  return failures ? 1 : 0;
}
