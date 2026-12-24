// SPDX-FileCopyrightText: 2026 Stuart Parmenter
// SPDX-License-Identifier: MIT

// @file pictures.h
// @brief Pictures that show missing grey levels: ramps, and slow dark scenes

#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

static constexpr const char *const PICTURES[] = {"ramps, 0 to 255", "ramps, 0 to 63", "sunset", "dim lights"};
static constexpr int PICTURE_COUNT = 4;

struct Light {
  float r, g, b;               // at its center
  float x, y, size_x, size_y;  // shares of the display
};

static inline void draw_lights(const std::vector<Light> &lights, int width, int height, uint8_t *rgb) {
  // A light is the product of a curve across and a curve down
  std::vector<float> across(lights.size() * width), down(lights.size());
  const auto curve = [](float position, float center, float size) {
    const float distance = (position - center) / size;
    return expf(-distance * distance);
  };
  for (size_t i = 0; i < lights.size(); i++) {
    for (int x = 0; x < width; x++)
      across[(i * width) + x] = curve(static_cast<float>(x) / width, lights[i].x, lights[i].size_x);
  }
  for (int y = 0; y < height; y++) {
    for (size_t i = 0; i < lights.size(); i++)
      down[i] = curve(static_cast<float>(y) / height, lights[i].y, lights[i].size_y);
    for (int x = 0; x < width; x++) {
      float r = 0, g = 0, b = 0;
      for (size_t i = 0; i < lights.size(); i++) {
        const float light = across[(i * width) + x] * down[i];
        r += lights[i].r * light;
        g += lights[i].g * light;
        b += lights[i].b * light;
      }
      *rgb++ = static_cast<uint8_t>(std::min(r, 255.0f) + 0.5f);
      *rgb++ = static_cast<uint8_t>(std::min(g, 255.0f) + 0.5f);
      *rgb++ = static_cast<uint8_t>(std::min(b, 255.0f) + 0.5f);
    }
  }
}

// Four bands, white, red, green and blue, from black to `top`
static inline void draw_ramps(int top, int width, int height, uint8_t *rgb) {
  for (int y = 0; y < height; y++) {
    const int band = y * 4 / height;
    for (int x = 0; x < width; x++) {
      const auto value = static_cast<uint8_t>(((x * top) + (width / 2)) / (width - 1));
      *rgb++ = band == 0 || band == 1 ? value : 0;
      *rgb++ = band == 0 || band == 2 ? value : 0;
      *rgb++ = band == 0 || band == 3 ? value : 0;
    }
  }
}

static inline void draw_picture(int picture, float seconds, int width, int height, uint8_t *rgb) {
  if (picture <= 1) {
    draw_ramps(picture == 0 ? 255 : 63, width, height, rgb);
  } else if (picture == 2) {  // a sun that slides along the horizon
    draw_lights({{140, 75, 25, 0.5f + (0.26f * sinf(seconds / 3)), 0.95f, 0.23f, 0.34f},
                 {75, 25, 12, 0.5f, 1.0f, 3.0f, 0.4f},
                 {4, 4, 22, 0.5f, 0.0f, 3.0f, 0.9f}},
                width, height, rgb);
  } else {  // dim lights that drift on black
    std::vector<Light> lights = {
        {8, 25, 63, 0, 0, 0.2f, 0.37f}, {50, 8, 38, 0, 0, 0.2f, 0.37f}, {4, 46, 25, 0, 0, 0.2f, 0.37f}};
    for (size_t i = 0; i < lights.size(); i++) {
      lights[i].x = 0.5f + (0.36f * sinf((seconds / 4) + (2.1f * i)));
      lights[i].y = 0.5f + (0.28f * cosf((seconds / 3) + (1.7f * i)));
    }
    draw_lights(lights, width, height, rgb);
  }
}
