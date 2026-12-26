#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>

inline float snapToBufferPixel(float value, float scale) {
  const float safeScale = std::max(1.0F, scale);
  return std::round(value * safeScale) / safeScale;
}

inline float floorToBufferPixel(float value, float scale) {
  const float safeScale = std::max(1.0F, scale);
  return std::floor(value * safeScale) / safeScale;
}

inline float ceilToBufferPixel(float value, float scale) {
  const float safeScale = std::max(1.0F, scale);
  return std::ceil(value * safeScale) / safeScale;
}

inline void hashCombine(std::size_t& seed, std::size_t v) {
  seed ^= v + 0x9E3779B97F4A7C15ULL + (seed << 12) + (seed >> 4);
}
