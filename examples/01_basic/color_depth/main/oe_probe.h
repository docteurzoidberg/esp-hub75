// SPDX-FileCopyrightText: 2026 Stuart Parmenter
// SPDX-License-Identifier: MIT

// @file oe_probe.h
// @brief Reads the driver's OE signal back on its own pin, while the panel runs
//
// An RMT receiver listens to the OE pin (nothing to wire) and times every pulse. From these pulses come the refresh
// rate, the time each bit plane is lit, and the number of grey levels the 256 input values really give. ESP32-S3 only.

#pragma once

#include "color/color_lut.h"
#include "hub75_config.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

#include <driver/rmt_rx.h>
#include <esp_err.h>
#include <esp_heap_caps.h>
#include <esp_rom_gpio.h>
#include <freertos/FreeRTOS.h>  // NOLINT(misc-header-include-cycle)
#include <freertos/task.h>
#include <soc/gpio_sig_map.h>

class OeProbe {
 public:
  struct Result {
    int transition;                // lsbMsbTransitionBit: the bits 0 to this one are sent once
    float refresh_hz;              // measured
    std::vector<float> window_ns;  // how long OE is low in each bit plane's buffer
    std::vector<float> light_ns;   // how long each bit lights a pixel in a refresh
    int levels;                    // distinct lit times of the 256 input values, through the driver's LUT
    int darker;                    // input values darker than the one before
  };

  // rows: how many the panel addresses one after the other
  bool begin(int pin, int rows, int min_refresh_hz) {
    pin_ = pin;
    rows_ = rows;
    min_refresh_hz_ = min_refresh_hz;
    symbols_ = static_cast<rmt_symbol_word_t *>(
        heap_caps_aligned_calloc(64, SYMBOLS, sizeof(rmt_symbol_word_t), MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL));
    rmt_rx_channel_config_t config = {};
    config.gpio_num = static_cast<gpio_num_t>(pin);  // only adds an input to the pin: OE still goes out
    config.clk_src = RMT_CLK_SRC_DEFAULT;
    config.resolution_hz = 80000000;
    config.mem_block_symbols = SYMBOLS;
    config.flags.with_dma = true;
    rmt_rx_event_callbacks_t callbacks = {};
    callbacks.on_recv_done = on_done;
    return symbols_ != nullptr && rmt_new_rx_channel(&config, &channel_) == ESP_OK &&
           rmt_rx_register_event_callbacks(channel_, &callbacks, this) == ESP_OK && rmt_enable(channel_) == ESP_OK;
  }

  // Listens for 40 ms. Returns false if there is nothing to measure (brightness 0, a clock too slow for the capture).
  bool measure(Result &result) {
    std::vector<Pulse> pulses;
    if (!capture(pulses) || pulses.size() < 3)
      return false;

    // The buffers follow one another at a steady pace, each pulse in the middle of its own. A buffer may have no
    // pulse at all (a window shorter than a pixel clock), so each pulse is placed by its time, not by its number.
    double closest = INFINITY;
    for (size_t i = 1; i < pulses.size(); i++)
      closest = std::min(closest, pulses[i].middle - pulses[i - 1].middle);
    int last = 0;
    for (size_t i = 1; i < pulses.size(); i++)
      last += static_cast<int>(lround((pulses[i].middle - pulses[i - 1].middle) / closest));
    const double buffer_ns = (pulses.back().middle - pulses.front().middle) / last;
    std::vector<float> windows(last + 1);
    float longest = 0;
    for (const Pulse &pulse : pulses) {
      windows[lround((pulse.middle - pulses.front().middle) / buffer_ns)] = pulse.lit;
      longest = std::max(longest, pulse.lit);
    }

    const std::vector<int> order = send_order(buffer_ns, result.transition);
    const size_t sends = order.size(), rows = windows.size() / sends;
    if (rows < 2)
      return false;
    result.refresh_hz = static_cast<float>(1e9 / (buffer_ns * sends * rows_));

    // Which buffer is the first one? The place in the row where the windows fit best.
    size_t place = 0;
    float best = INFINITY;
    for (size_t shift = 0; shift < sends; shift++) {
      float error = 0;
      for (size_t i = 0; i < windows.size(); i++)
        error += fabsf(windows[i] - (longest * window_share(order[(i + shift) % sends], result.transition)));
      if (error < best) {
        best = error;
        place = shift;
      }
    }
    std::vector<int> count(HUB75_BIT_DEPTH);
    result.window_ns.assign(HUB75_BIT_DEPTH, 0);
    for (size_t i = 0; i < rows * sends; i++) {
      const int bit = order[(i + place) % sends];
      result.window_ns[bit] += windows[i];
      count[bit]++;
    }
    for (int bit = 0; bit < HUB75_BIT_DEPTH; bit++)
      result.window_ns[bit] /= count[bit];

    // While a buffer is shifted in, the panel shows the one latched before it
    result.light_ns.assign(HUB75_BIT_DEPTH, 0);
    for (size_t i = 0; i < sends; i++)
      result.light_ns[order[i]] += result.window_ns[order[(i + 1) % sends]];
    count_levels(result);
    return true;
  }

 private:
  struct Pulse {
    double middle;  // ns, since the start of the capture
    float lit;      // ns OE is low
  };
  static constexpr size_t SYMBOLS = 4096;
  static constexpr float TICK_NS = 12.5f;
  static constexpr uint32_t RX_SIGNAL = RMT_SIG_IN3_IDX;  // the last channel, the one with DMA

  static bool IRAM_ATTR on_done(rmt_channel_handle_t /*channel*/, const rmt_rx_done_event_data_t *event, void *self) {
    auto *probe = static_cast<OeProbe *>(self);
    probe->received_ = event->num_symbols;
    probe->done_ = true;
    return false;
  }

  bool capture(std::vector<Pulse> &pulses) {
    esp_rom_gpio_connect_in_signal(pin_, RX_SIGNAL, false);
    done_ = false;
    rmt_receive_config_t config = {};
    config.signal_range_max_ns = 200000;  // a level held this long ends the capture
    if (rmt_receive(channel_, symbols_, SYMBOLS * sizeof(rmt_symbol_word_t), &config) != ESP_OK)
      return false;
    vTaskDelay(pdMS_TO_TICKS(40));
    esp_rom_gpio_connect_in_signal(GPIO_MATRIX_CONST_ONE_INPUT, RX_SIGNAL, false);  // and this holds it
    vTaskDelay(pdMS_TO_TICKS(20));
    if (!done_)
      return false;
    double now = 0, start = 0;
    bool lit = false;
    for (size_t i = 0; i < received_; i++) {
      const rmt_symbol_word_t symbol = symbols_[i];
      for (int half = 0; half < 2; half++) {
        const int level = half == 0 ? symbol.level0 : symbol.level1;
        const int ticks = half == 0 ? symbol.duration0 : symbol.duration1;
        if (level == 0 && !lit) {
          start = now;
        } else if (level == 1 && lit) {
          pulses.push_back({(start + now) / 2, static_cast<float>(now - start)});
        }
        lit = level == 0;
        now += ticks * TICK_NS;
      }
    }
    // The capture starts and ends anywhere, in the middle of a pulse too
    if (pulses.size() < 2)
      return false;
    pulses.erase(pulses.begin());
    pulses.pop_back();
    return true;
  }

  // The buffers of a row in the order they are sent, with the driver's choice of lsbMsbTransitionBit
  std::vector<int> send_order(double buffer_ns, int &transition) const {
    std::vector<int> order;
    for (transition = 0;; transition++) {
      order.clear();
      for (int bit = 0; bit < HUB75_BIT_DEPTH; bit++)
        order.insert(order.end(), bit <= transition ? 1 : 1 << (bit - transition - 1), bit);
      const double refresh_hz = 1e9 / (buffer_ns * order.size() * rows_);
      if (refresh_hz + 0.05 >= min_refresh_hz_ || transition == HUB75_BIT_DEPTH - 1)
        return order;
    }
  }

  // The share of a whole window a buffer is expected to have: only to recognise the buffers, not in the results
  static float window_share(int buffer_bit, int transition) {
#if HUB75_LSB_OE_WEIGHTING
    const int lit_bit = buffer_bit == 0 ? HUB75_BIT_DEPTH - 1 : buffer_bit - 1;
    const int full_bit = std::min(transition + 1, HUB75_BIT_DEPTH - 1);
    return lit_bit < full_bit ? 1.0f / (1 << (full_bit - lit_bit)) : 1.0f;
#else
    return 1.0f;
#endif
  }

  void count_levels(Result &result) const {
    std::vector<uint16_t> lut(hub75::get_lut(), hub75::get_lut() + 256);
#if !HUB75_LSB_OE_WEIGHTING
    if (result.transition > 0)
      hub75::adjust_lut_for_bcm(lut.data(), HUB75_BIT_DEPTH, result.transition);  // as the driver does
#endif
    std::vector<float> light;
    result.darker = 0;
    for (const uint16_t value : lut) {
      float ns = 0;
      for (int bit = 0; bit < HUB75_BIT_DEPTH; bit++)
        ns += (value >> bit & 1) * result.light_ns[bit];
      if (!light.empty() && ns < light.back() - TICK_NS)
        result.darker++;
      light.push_back(ns);
    }
    std::sort(light.begin(), light.end());
    result.levels = 1;
    for (size_t i = 1; i < light.size(); i++)
      result.levels += light[i] - light[i - 1] > TICK_NS;
  }

  int pin_ = -1, rows_ = 0, min_refresh_hz_ = 0;
  rmt_channel_handle_t channel_ = nullptr;
  rmt_symbol_word_t *symbols_ = nullptr;
  volatile size_t received_ = 0;
  volatile bool done_ = false;
};
