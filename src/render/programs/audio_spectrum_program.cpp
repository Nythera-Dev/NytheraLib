#include "render/programs/audio_spectrum_program.h"

#include "render/core/render_styles.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <stdexcept>
#include <vector>

namespace {

  constexpr float kGapToBarRatio = 0.5F;

  constexpr char kVertexShaderSource[] = R"(
precision highp float;

attribute vec2 a_position;
attribute vec4 a_color;
uniform vec2 u_surface_size;
uniform vec2 u_pixel_scale;
uniform float u_snap_to_device;
uniform mat3 u_transform;
varying vec4 v_color;

vec2 to_ndc(vec2 pixel_pos) {
    vec2 normalized = pixel_pos / u_surface_size;
    return vec2(normalized.x * 2.0 - 1.0, 1.0 - normalized.y * 2.0);
}

void main() {
    vec3 pixel = u_transform * vec3(a_position, 1.0);
    if (u_snap_to_device > 0.5) {
        pixel.xy = floor(pixel.xy * u_pixel_scale + 0.5) / u_pixel_scale;
    }
    v_color = a_color;
    gl_Position = vec4(to_ndc(pixel.xy), 0.0, 1.0);
}
)";

  constexpr char kFragmentShaderSource[] = R"(
precision highp float;

varying vec4 v_color;

void main() {
    gl_FragColor = v_color;
}
)";

  Color colorAt(const Color& low, const Color& high, float t) noexcept {
    t = std::clamp(t, 0.0F, 1.0F);
    return Color{
        .r = low.r + (high.r - low.r) * t,
        .g = low.g + (high.g - low.g) * t,
        .b = low.b + (high.b - low.b) * t,
        .a = low.a + (high.a - low.a) * t,
    };
  }

  void pushVertex(std::vector<GLfloat>& out, float x, float y, const Color& color) {
    const float alpha = std::clamp(color.a, 0.0F, 1.0F);
    out.push_back(x);
    out.push_back(y);
    out.push_back(color.r * alpha);
    out.push_back(color.g * alpha);
    out.push_back(color.b * alpha);
    out.push_back(alpha);
  }

  void
  pushQuad(std::vector<GLfloat>& out, float x0, float y0, float x1, float y1, const Color& color) {
    if (x1 <= x0 || y1 <= y0 || color.a <= 0.0F) {
      return;
    }
    pushVertex(out, x0, y0, color);
    pushVertex(out, x1, y0, color);
    pushVertex(out, x0, y1, color);
    pushVertex(out, x0, y1, color);
    pushVertex(out, x1, y0, color);
    pushVertex(out, x1, y1, color);
  }

  float snapToPixel(float value, float pixelScale) {
    return std::floor(value * pixelScale + 0.5F) / pixelScale;
  }

  template <typename Float> Float smoothstep(Float t) {
    const Float u = std::clamp(t, Float{0}, Float{1});
    return u * u * (Float{3} - Float{2} * u);
  }

  float barDisplacement(
      std::span<const float> values,
      const AudioSpectrumStyle& style,
      int index,
      float extent
  ) {
    const int count = static_cast<int>(values.size());
    const int band = style.mirrored ? (index < count ? count - 1 - index : index - count) : index;
    const int source = style.reversed ? count - 1 - band : band;
    return std::clamp(values[static_cast<std::size_t>(source)], 0.0F, 1.0F) * extent;
  }

  std::vector<float>
  waveControlPoints(std::span<const float> values, const AudioSpectrumStyle& style) {
    const int barCount = static_cast<int>(values.size()) * (style.mirrored ? 2 : 1);
    // Wave renders from a fixed number of control points pooled from the band data, so
    // hill width follows the widget size; wave widgets request exactly this many bands.
    // The baseline lifts valleys so the silhouette reads as one rolling wave, not teeth.
    constexpr float kWaveBaseline = 0.10F;
    const int pointCount = std::min(barCount, kAudioSpectrumWaveBands);
    std::vector<float> wavePoints(static_cast<std::size_t>(pointCount));
    for (int i = 0; i < pointCount; ++i) {
      const int s0 = i * barCount / pointCount;
      const int s1 = std::max(s0 + 1, (i + 1) * barCount / pointCount);
      float sum = 0.0F;
      for (int j = s0; j < s1; ++j) {
        sum += barDisplacement(values, style, j, 1.0F);
      }
      wavePoints[static_cast<std::size_t>(i)] = kWaveBaseline
          + (1.0F - kWaveBaseline) * std::pow(sum / static_cast<float>(s1 - s0), 0.4F);
    }

    // Blur across control points so raw FFT comb structure doesn't cut narrow teeth.
    std::vector<float> smoothed(wavePoints.size());
    for (int i = 0; i < pointCount; ++i) {
      const auto get = [&wavePoints, pointCount](int idx) -> float {
        return wavePoints[static_cast<std::size_t>(std::clamp(idx, 0, pointCount - 1))];
      };
      smoothed[static_cast<std::size_t>(i)] =
          0.25F * get(i - 1) + 0.5F * get(i) + 0.25F * get(i + 1);
    }
    return smoothed;
  }

  float sampleWave(std::span<const float> points, float position) {
    const int pointCount = static_cast<int>(points.size());
    const float clamped = std::clamp(position, 0.0F, static_cast<float>(pointCount) - 1.0F);
    const float fi = std::floor(clamped);
    const int i = static_cast<int>(fi);
    const float frac = clamped - fi;
    const auto get = [points, pointCount](int idx) -> float {
      return points[static_cast<std::size_t>(std::clamp(idx, 0, pointCount - 1))];
    };
    // Filled Wave retains its accepted response at control-point samples.
    if (frac == 0.0F) {
      return get(i);
    }
    const float p0 = get(i - 1);
    const float p1 = get(i);
    const float p2 = get(i + 1);
    const float p3 = get(i + 2);
    const float t2 = frac * frac;
    const float t3 = t2 * frac;
    return (1.0F / 6.0F)
        * ((-t3 + 3.0F * t2 - 3.0F * frac + 1.0F) * p0
           + (3.0F * t3 - 6.0F * t2 + 4.0F) * p1
           + (-3.0F * t3 + 3.0F * t2 + 3.0F * frac + 1.0F) * p2
           + t3 * p3);
  }

  float waveEdgeFadeAt(float progress) {
    constexpr float kWaveEdgeFade = 0.18F;
    return smoothstep(progress / kWaveEdgeFade)
        * smoothstep((progress - 1.0F) / ((1.0F - kWaveEdgeFade) - 1.0F));
  }

  float waveEdgeFade(float position, int pointCount) {
    return waveEdgeFadeAt(pointCount <= 1 ? 0.0F : position / static_cast<float>(pointCount - 1));
  }

  int waveSlices(float length, float pixelScale, int pointCount) {
    constexpr int kTessellation = 4;
    const auto minSlices = static_cast<int>(length * pixelScale / 3.0F);
    return std::clamp(minSlices, pointCount * kTessellation, 1024);
  }

  float waveHeight(
      std::span<const float> points,
      float position,
      float crossAxisLength,
      float crossPixelScale,
      float scale
  ) {
    return std::max(1.0F / crossPixelScale, sampleWave(points, position) * scale * crossAxisLength);
  }

  float wavePositionAtSlice(int slice, int totalSlices, int pointCount) {
    return static_cast<float>(slice)
        * static_cast<float>(pointCount)
        / static_cast<float>(totalSlices);
  }

  float waveTop(
      std::span<const float> points,
      float position,
      float crossAxisLength,
      float crossPixelScale,
      float offset,
      float scale
  ) {
    return crossAxisLength
        - waveHeight(points, position + offset, crossAxisLength, crossPixelScale, scale)
        * waveEdgeFade(position, static_cast<int>(points.size()));
  }

  constexpr float kPulseLength = 152.0F;

  float restingPulse(double progress, float span, float crossAxis) {
    constexpr std::array lobes{0.72, 0.84, 1.0, 0.93, 1.0, 0.83, 0.94};
    const double t = progress;
    const double phase = (1.0 - (1.0 - t) * span / kPulseLength) * lobes.size();
    const double centre = std::clamp(phase - 0.5, 0.0, lobes.size() - 1.0);
    const auto left = static_cast<std::size_t>(centre);
    const auto right = std::min(left + 1, lobes.size() - 1);
    const double lobe =
        std::lerp(lobes[left], lobes[right], smoothstep(centre - static_cast<double>(left)));
    const double amplitude = std::min({crossAxis * 0.33, span * 0.10, 11.0});
    return static_cast<float>(
        amplitude
        * 0.43
        * lobe
        * smoothstep(progress / 0.8)
        * smoothstep((1.0 - progress) / 0.07)
        * std::sin(std::numbers::pi * phase)
    );
  }

  Vec2 segmentNormal(Vec2 from, Vec2 to) {
    const float dx = to.x - from.x;
    const float dy = to.y - from.y;
    const float length = std::hypot(dx, dy);
    return length > 0.0F ? Vec2{-dy / length, dx / length} : Vec2{0.0F, 1.0F};
  }

  // Integrate soft radial samples along the stroke. Wide offset strips fold over
  // themselves inside tight pulse bends, producing hard seams in the light.
  void pushGlow(
      std::vector<GLfloat>& vertices,
      std::span<const Vec2> path,
      bool horizontal,
      Color accent,
      float level
  ) {
    constexpr std::size_t kSlices = 12;
    static const auto directions = [] {
      std::array<Vec2, kSlices + 1> result{};
      for (std::size_t i = 0; i < kSlices; ++i) {
        const float angle = 2.0F * std::numbers::pi_v<float> * static_cast<float>(i) / kSlices;
        result[i] = {std::cos(angle), std::sin(angle)};
      }
      result.back() = result.front();
      return result;
    }();
    // A bright inner falloff and a broad, diffuse outer tail, sampled every
    // four logical pixels. Scale the last sample for partial steps during seeks.
    constexpr std::array radii{0.F, 4.F, 8.F, 13.F, 19.F, 26.F};
    constexpr std::array weights{0.80F, 0.53F, 0.175F, 0.065F, 0.019F, 0.F};
    constexpr float spacing = 4.F;
    const float width = path.back().x;
    const float strength = accent.a * std::lerp(0.78F, 1.08F, level);
    std::size_t next = 1;
    for (float start = 0; start < width; start += spacing) {
      const float step = std::min(spacing, width - start);
      const float x = start + step * 0.5F;
      while (next + 1 < path.size() && path[next].x < x) {
        ++next;
      }
      const auto a = path[next - 1];
      const auto b = path[next];
      const float y = std::lerp(a.y, b.y, (x - a.x) / (b.x - a.x));
      const float t = x / width;
      // Keep light along the full trail and concentrate the extra bloom at the tip.
      const float cubic = t * t * t;
      const float ramp = 0.015F + 0.39F * t + 0.27F * t * t + 0.44F * cubic * cubic;
      const float opacity = strength * ramp * step / spacing;
      const auto emit = [&](std::size_t ring, Vec2 direction) {
        const float u = x + direction.x * radii[ring];
        const float v = y + direction.y * radii[ring];
        auto color = accent;
        color.a = opacity * weights[ring];
        pushVertex(vertices, horizontal ? u : v, horizontal ? v : u, color);
      };
      for (std::size_t i = 1; i < directions.size(); ++i) {
        for (std::size_t r = 1; r < radii.size(); ++r) {
          emit(r - 1, directions[i - 1]);
          emit(r, directions[i - 1]);
          emit(r, directions[i]);
          if (r > 1) {
            emit(r, directions[i]);
            emit(r - 1, directions[i]);
            emit(r - 1, directions[i - 1]);
          }
        }
      }
    }
  }

  void pushStroke(
      std::vector<GLfloat>& vertices,
      std::span<const Vec2> path,
      float radius,
      float antialias,
      bool horizontal,
      const AudioSpectrumStyle& style
  ) {
    const auto emit = [&](Vec2 point, const Color& color) {
      pushVertex(vertices, horizontal ? point.x : point.y, horizontal ? point.y : point.x, color);
    };
    const auto offset = [](Vec2 point, Vec2 normal, float distance) {
      return Vec2{point.x + normal.x * distance, point.y + normal.y * distance};
    };
    const auto clear = [](Color color) {
      color.a = 0.0F;
      return color;
    };
    const auto quad = [&](Vec2 a,
                          Vec2 b,
                          Vec2 c,
                          Vec2 d,
                          Color colorA,
                          Color colorB,
                          Color colorC,
                          Color colorD) {
      emit(a, colorA);
      emit(b, colorB);
      emit(c, colorC);
      emit(c, colorC);
      emit(b, colorB);
      emit(d, colorD);
    };
    const auto section = [&](Vec2 point, Vec2 normal) {
      return std::array{
          offset(point, normal, -radius - antialias),
          offset(point, normal, -radius),
          offset(point, normal, radius),
          offset(point, normal, radius + antialias)
      };
    };

    const auto firstNormal = segmentNormal(path[0], path[1]);
    const auto lastNormal = segmentNormal(path[path.size() - 2], path.back());
    Vec2 previousNormal = firstNormal;
    auto previous = section(path.front(), firstNormal);
    Color previousColor = style.color1;
    for (std::size_t i = 1; i < path.size(); ++i) {
      const auto nextNormal =
          i + 1 < path.size() ? segmentNormal(path[i], path[i + 1]) : lastNormal;
      const float dot = previousNormal.x * nextNormal.x + previousNormal.y * nextNormal.y;
      // The bisector meets both sides of the adjacent stroke segments. Limit its length at
      // sharp bends so one join cannot spike past the rest of the stroke.
      const float inverse = 1.0F / std::max(1.0F + dot, 0.5F);
      const Vec2 join{
          (previousNormal.x + nextNormal.x) * inverse,
          (previousNormal.y + nextNormal.y) * inverse,
      };
      const auto current = section(path[i], join);
      const float progress = path[i].x / path.back().x;
      const Color color = colorAt(style.color1, style.color2, progress);
      quad(
          previous[0],
          current[0],
          previous[1],
          current[1],
          clear(previousColor),
          clear(color),
          previousColor,
          color
      );
      quad(
          previous[1],
          current[1],
          previous[2],
          current[2],
          previousColor,
          color,
          previousColor,
          color
      );
      quad(
          previous[2],
          current[2],
          previous[3],
          current[3],
          previousColor,
          color,
          clear(previousColor),
          clear(color)
      );
      previousNormal = nextNormal;
      previous = current;
      previousColor = color;
    }

    const auto cap = [&](Vec2 endpoint, Vec2 normal, float direction, Color color) {
      constexpr int kCapSlices = 12;
      const Vec2 tangent{normal.y, -normal.x};
      auto unit = normal;
      for (int i = 1; i <= kCapSlices; ++i) {
        const float angle = std::numbers::pi_v<float> * static_cast<float>(i) / kCapSlices;
        const float cosine = std::cos(angle);
        const float sine = std::sin(angle) * direction;
        const Vec2 next{cosine * normal.x + sine * tangent.x, cosine * normal.y + sine * tangent.y};
        const Vec2 inner = offset(endpoint, unit, radius);
        const Vec2 nextInner = offset(endpoint, next, radius);
        emit(endpoint, color);
        emit(inner, color);
        emit(nextInner, color);
        quad(
            inner,
            nextInner,
            offset(endpoint, unit, radius + antialias),
            offset(endpoint, next, radius + antialias),
            color,
            color,
            clear(color),
            clear(color)
        );
        unit = next;
      }
    };
    cap(path.front(), firstNormal, -1.0F, style.color1);
    cap(path.back(), lastNormal, 1.0F, style.color2);
  }

} // namespace

void AudioSpectrumProgram::ensureInitialized() {
  if (m_program.isValid()) {
    return;
  }

  m_program.create(kVertexShaderSource, kFragmentShaderSource);
  m_positionLocation = glGetAttribLocation(m_program.id(), "a_position");
  m_colorLocation = glGetAttribLocation(m_program.id(), "a_color");
  m_surfaceSizeLocation = glGetUniformLocation(m_program.id(), "u_surface_size");
  m_pixelScaleLocation = glGetUniformLocation(m_program.id(), "u_pixel_scale");
  m_snapToDeviceLocation = glGetUniformLocation(m_program.id(), "u_snap_to_device");
  m_transformLocation = glGetUniformLocation(m_program.id(), "u_transform");

  if (m_positionLocation < 0
      || m_colorLocation < 0
      || m_surfaceSizeLocation < 0
      || m_pixelScaleLocation < 0
      || m_snapToDeviceLocation < 0
      || m_transformLocation < 0) {
    throw std::runtime_error("failed to query audio spectrum shader locations");
  }
}

void AudioSpectrumProgram::destroy() {
  m_program.destroy();
  m_positionLocation = -1;
  m_colorLocation = -1;
  m_surfaceSizeLocation = -1;
  m_pixelScaleLocation = -1;
  m_snapToDeviceLocation = -1;
  m_transformLocation = -1;
  m_vertices.clear();
  m_vertices.shrink_to_fit();
}

void AudioSpectrumProgram::abandon() noexcept { m_program.abandon(); }

void AudioSpectrumProgram::draw(
    float surfaceWidth,
    float surfaceHeight,
    float pixelScaleX,
    float pixelScaleY,
    float width,
    float height,
    const AudioSpectrumStyle& style,
    std::span<const float> values,
    const Mat3& transform
) const {
  if (!m_program.isValid() || width <= 0.0F || height <= 0.0F || values.empty()) {
    return;
  }

  const int valueCount = static_cast<int>(values.size());
  const int barCount = style.mirrored ? valueCount * 2 : valueCount;
  if (barCount <= 0) {
    return;
  }

  const bool horizontal = style.orientation == AudioSpectrumOrientation::Horizontal;
  const float safePixelScaleX = std::max(0.001F, pixelScaleX);
  const float safePixelScaleY = std::max(0.001F, pixelScaleY);
  const float mainPixelScale = horizontal ? safePixelScaleX : safePixelScaleY;
  const float crossPixelScale = horizontal ? safePixelScaleY : safePixelScaleX;
  const float mainAxisLen = horizontal ? width : height;
  const float crossAxisLen = horizontal ? height : width;
  const int gapCount = std::max(0, barCount - 1);
  const float weightedSlots =
      static_cast<float>(barCount) + static_cast<float>(gapCount) * kGapToBarRatio;
  const float devicePixel = 1.0F / mainPixelScale;
  const bool compactBars = mainAxisLen * mainPixelScale < static_cast<float>(barCount + gapCount);
  const float barThickness = compactBars
      ? mainAxisLen / static_cast<float>(barCount)
      : std::max(
            devicePixel,
            std::floor(mainAxisLen / std::max(1.0F, weightedSlots) * mainPixelScale)
                / mainPixelScale
        );
  const float gapThickness = compactBars || gapCount == 0
      ? 0.0F
      : std::max(
            devicePixel,
            std::floor(barThickness * kGapToBarRatio * mainPixelScale) / mainPixelScale
        );
  const float stride = barThickness + gapThickness;
  const float used =
      barThickness * static_cast<float>(barCount) + gapThickness * static_cast<float>(gapCount);
  const float startOffset =
      std::floor(std::max(0.0F, (mainAxisLen - used) * 0.5F) * mainPixelScale) / mainPixelScale;

  m_vertices.clear();
  m_vertices.reserve(static_cast<std::size_t>(barCount) * 6U * 6U);

  if (style.wave) {
    const auto points = waveControlPoints(values, style);
    const int pointCount = static_cast<int>(points.size());
    const int totalSlices = waveSlices(mainAxisLen, mainPixelScale, pointCount);
    m_vertices.reserve(static_cast<std::size_t>(totalSlices) * 24U * 6U);
    // Half-device-pixel skirt with a per-vertex alpha ramp acts as edge antialiasing.
    const float aa = 0.5F / crossPixelScale;
    const float sliceWidth = mainAxisLen / static_cast<float>(totalSlices);
    const auto emitWaveLayer = [&](float offset, float scale, bool solidColor2) {
      for (int s = 0; s < totalSlices; ++s) {
        const float pos0 = wavePositionAtSlice(s, totalSlices, pointCount);
        const float pos1 = wavePositionAtSlice(s + 1, totalSlices, pointCount);
        const float x0 = static_cast<float>(s) * sliceWidth;
        const float x1 = static_cast<float>(s + 1) * sliceWidth;
        const float topY0 = waveTop(points, pos0, crossAxisLen, crossPixelScale, offset, scale);
        const float topY1 = waveTop(points, pos1, crossAxisLen, crossPixelScale, offset, scale);
        const float bottomY = crossAxisLen;

        const float t0 = pointCount <= 1
            ? 0.0F
            : std::clamp(pos0 / static_cast<float>(pointCount - 1), 0.0F, 1.0F);
        const float t1 = pointCount <= 1
            ? 0.0F
            : std::clamp(pos1 / static_cast<float>(pointCount - 1), 0.0F, 1.0F);
        Color color0 = solidColor2 ? style.color2 : colorAt(style.color1, style.color2, t0);
        Color color1 = solidColor2 ? style.color2 : colorAt(style.color1, style.color2, t1);
        Color fade0 = color0;
        fade0.a = 0.0F;
        Color fade1 = color1;
        fade1.a = 0.0F;

        if (horizontal) {
          pushVertex(m_vertices, x0, topY0 - aa, fade0);
          pushVertex(m_vertices, x1, topY1 - aa, fade1);
          pushVertex(m_vertices, x0, topY0 + aa, color0);
          pushVertex(m_vertices, x0, topY0 + aa, color0);
          pushVertex(m_vertices, x1, topY1 - aa, fade1);
          pushVertex(m_vertices, x1, topY1 + aa, color1);
          pushVertex(m_vertices, x0, topY0 + aa, color0);
          pushVertex(m_vertices, x0, bottomY, color0);
          pushVertex(m_vertices, x1, topY1 + aa, color1);
          pushVertex(m_vertices, x0, bottomY, color0);
          pushVertex(m_vertices, x1, bottomY, color1);
          pushVertex(m_vertices, x1, topY1 + aa, color1);
        } else {
          pushVertex(m_vertices, topY0 - aa, x0, fade0);
          pushVertex(m_vertices, topY1 - aa, x1, fade1);
          pushVertex(m_vertices, topY0 + aa, x0, color0);
          pushVertex(m_vertices, topY0 + aa, x0, color0);
          pushVertex(m_vertices, topY1 - aa, x1, fade1);
          pushVertex(m_vertices, topY1 + aa, x1, color1);
          pushVertex(m_vertices, topY0 + aa, x0, color0);
          pushVertex(m_vertices, bottomY, x0, color0);
          pushVertex(m_vertices, topY1 + aa, x1, color1);
          pushVertex(m_vertices, bottomY, x0, color0);
          pushVertex(m_vertices, bottomY, x1, color1);
          pushVertex(m_vertices, topY1 + aa, x1, color1);
        }
      }
    };

    // Secondary echo wave drawn in front of the main curve in the secondary color,
    // phase-shifted and scaled down so its peaks layer over the main wave.
    constexpr float kWaveSecondaryOffset = 0.3F;
    constexpr float kWaveSecondaryScale = 0.55F;
    emitWaveLayer(0.0F, 1.0F, false);
    emitWaveLayer(static_cast<float>(pointCount) * kWaveSecondaryOffset, kWaveSecondaryScale, true);
  } else {
    for (int i = 0; i < barCount; ++i) {
      const float extent = barDisplacement(values, style, i, crossAxisLen);
      float crossPixels = std::max(1.0F, std::floor(extent * crossPixelScale + 0.5F));
      if (style.centered && crossPixels > 1.0F) {
        crossPixels = std::max(2.0F, std::round(crossPixels * 0.5F) * 2.0F);
      }
      const float crossSize = crossPixels / crossPixelScale;

      float mainStart = compactBars
          ? startOffset + static_cast<float>(i) * stride
          : snapToPixel(startOffset + static_cast<float>(i) * stride, mainPixelScale);
      float mainEnd = mainStart + barThickness;
      if (mainStart < 0.0F) {
        mainEnd -= mainStart;
        mainStart = 0.0F;
      }
      if (mainEnd > mainAxisLen) {
        mainStart = std::max(0.0F, mainStart - (mainEnd - mainAxisLen));
        mainEnd = mainAxisLen;
      }
      float crossStart = snapToPixel(
          style.centered ? (crossAxisLen - crossSize) * 0.5F : crossAxisLen - crossSize,
          crossPixelScale
      );
      float crossEnd = crossStart + crossSize;
      if (crossStart < 0.0F) {
        crossEnd -= crossStart;
        crossStart = 0.0F;
      }
      if (crossEnd > crossAxisLen) {
        crossStart = std::max(0.0F, crossStart - (crossEnd - crossAxisLen));
        crossEnd = crossAxisLen;
      }
      const float t =
          barCount <= 1 ? 0.0F : static_cast<float>(i) / static_cast<float>(barCount - 1);
      const Color color = colorAt(style.color1, style.color2, t);

      if (horizontal) {
        pushQuad(m_vertices, mainStart, crossStart, mainEnd, crossEnd, color);
      } else {
        pushQuad(m_vertices, crossStart, mainStart, crossEnd, mainEnd, color);
      }
    }
  }

  const bool canSnapToDevice =
      !compactBars && std::abs(transform.m[1]) < 0.0001F && std::abs(transform.m[3]) < 0.0001F;
  drawVertices(
      surfaceWidth,
      surfaceHeight,
      safePixelScaleX,
      safePixelScaleY,
      transform,
      canSnapToDevice
  );
}

std::vector<Vec2> makeAudioSpectrumWavePath(
    float width,
    float height,
    float pixelScaleX,
    float pixelScaleY,
    const AudioSpectrumStyle& style,
    std::span<const float> values
) {
  if (width <= 0.0F || height <= 0.0F || values.empty()) {
    return {};
  }
  const bool horizontal = style.orientation == AudioSpectrumOrientation::Horizontal;
  const float mainPixelScale = std::max(0.001F, horizontal ? pixelScaleX : pixelScaleY);
  const float crossPixelScale = std::max(0.001F, horizontal ? pixelScaleY : pixelScaleX);
  const float mainAxis = horizontal ? width : height;
  const float crossAxis = horizontal ? height : width;

  const auto points = waveControlPoints(values, style);
  const auto pointCount = static_cast<int>(points.size());
  const int slices = waveSlices(mainAxis, mainPixelScale, pointCount);
  const float sliceWidth = mainAxis / static_cast<float>(slices);
  std::vector<Vec2> path;
  path.reserve(static_cast<std::size_t>(slices) + 1U);
  for (int i = 0; i <= slices; ++i) {
    const float position = wavePositionAtSlice(i, slices, pointCount);
    path.push_back({
        static_cast<float>(i) * sliceWidth,
        waveTop(points, position, crossAxis, crossPixelScale, 0.0F, 1.0F),
    });
  }
  return path;
}

std::vector<Vec2> makeAudioSpectrumStrokePath(
    float width,
    float height,
    float pixelScaleX,
    float pixelScaleY,
    const AudioSpectrumStyle& style,
    std::span<const float> values,
    const AudioSpectrumStroke& stroke
) {
  if (width <= 0.0F || height <= 0.0F || stroke.playedWidth <= 0.0F || stroke.thickness <= 0.0F) {
    return {};
  }

  const float safePixelScaleX = std::max(0.001F, pixelScaleX);
  const float safePixelScaleY = std::max(0.001F, pixelScaleY);
  const bool horizontal = style.orientation == AudioSpectrumOrientation::Horizontal;
  const float mainPixelScale = horizontal ? safePixelScaleX : safePixelScaleY;
  const float crossPixelScale = horizontal ? safePixelScaleY : safePixelScaleX;
  const float played = std::min(stroke.playedWidth, horizontal ? width : height);
  const float crossAxis = horizontal ? height : width;
  const float centre = crossAxis * 0.5F;
  const float radius = std::min(stroke.thickness, crossAxis) * 0.5F;
  const float antialias = 0.5F / crossPixelScale;

  std::vector<Vec2> path{{0.0F, centre}};
  if (stroke.restingPulse) {
    constexpr float kActivityFloor = 0.04F;
    const float peak = values.empty() ? 0.0F : *std::ranges::max_element(values);
    const float activity = smoothstep(peak / kActivityFloor);
    const float span = std::min(played, kPulseLength);
    // Anchor the complete active contour at the playhead. The played width
    // controls visibility only, never the band groups, signs or knot spacing.
    const float length = activity > 0.0F ? kPulseLength : span;
    const float join = played - length;
    // Keep disjoint frequency ranges wide enough for the stroke. A narrow transient
    // reaches its full bar height even when adjacent bands in the range are quiet.
    const int barCount = static_cast<int>(values.size()) * (style.mirrored ? 2 : 1);
    const int capacity = std::clamp(
        static_cast<int>(kPulseLength / (2.5F * stroke.thickness)),
        1,
        kAudioSpectrumWaveBands
    );
    const int count = activity > 0.0F ? std::min(barCount, capacity) : 0;
    const float travel = std::max(0.0F, centre - radius - antialias);
    std::array<float, kAudioSpectrumWaveBands + 2> knots{};
    for (int i = 0; i < count; ++i) {
      float extent = 0.0F;
      for (int j = i * barCount / count; j < (i + 1) * barCount / count; ++j) {
        extent = std::max(extent, barDisplacement(values, style, j, travel));
      }
      knots[static_cast<std::size_t>(i + 1)] = i % 2 == 0 ? -extent : extent;
    }

    // Include every extremum in the mesh. The two zero anchors give a level
    // join and return to the playhead without tapering the last (bass) band.
    const int segments = count + 1;
    const int restingSlices = std::max(1, static_cast<int>(std::ceil(length * 1.5F)));
    const int desired = count > 0
        ? std::max(waveSlices(length, mainPixelScale, count), restingSlices)
        : restingSlices;
    const int perSegment = (desired + segments - 1) / segments;
    const int slices = perSegment * segments;
    path.reserve(static_cast<std::size_t>(slices) + 2U);
    if (join > 0.0F) {
      path.push_back({join, centre});
    }

    Vec2 previous{join, centre};
    for (int i = 1; i <= slices; ++i) {
      const double t = static_cast<double>(i) / slices;
      const float x = i == slices ? played : join + static_cast<float>(t * length);
      const auto left = static_cast<std::size_t>(i / perSegment);
      const float local = static_cast<float>(i % perSegment) / static_cast<float>(perSegment);
      float displacement = 0.0F;
      if (i < slices) {
        displacement = std::lerp(knots[left], knots[left + 1], smoothstep(local));
        if (activity < 1.0F) {
          const double restT = join < 0.0F ? std::max(0.0F, x) / span : t;
          displacement = std::lerp(restingPulse(restT, span, crossAxis), displacement, activity);
        }
      }
      const Vec2 point{x, centre + displacement};
      if (x <= 0.0F) {
        previous = point;
        continue;
      }
      if (join < 0.0F && path.size() == 1) {
        // Intersect the first visible segment with the start of the rail.
        // Forcing the cut back to centre would stretch the emerging lobe.
        path.front().y = std::lerp(previous.y, point.y, -previous.x / (x - previous.x));
      }
      path.push_back(point);
    }
  } else {
    path.push_back({played, centre});
  }

  return path;
}

void AudioSpectrumProgram::drawStroke(
    float surfaceWidth,
    float surfaceHeight,
    float pixelScaleX,
    float pixelScaleY,
    float width,
    float height,
    const AudioSpectrumStyle& style,
    std::span<const float> values,
    const Mat3& transform,
    const AudioSpectrumStroke& stroke
) const {
  drawStroke(
      surfaceWidth,
      surfaceHeight,
      pixelScaleX,
      pixelScaleY,
      width,
      height,
      style,
      values,
      transform,
      stroke,
      std::nullopt
  );
}

void AudioSpectrumProgram::drawStroke(
    float surfaceWidth,
    float surfaceHeight,
    float pixelScaleX,
    float pixelScaleY,
    float width,
    float height,
    const AudioSpectrumStyle& style,
    std::span<const float> values,
    const Mat3& transform,
    const AudioSpectrumStroke& stroke,
    std::optional<float> glow
) const {
  if (!m_program.isValid()) {
    return;
  }
  const auto path =
      makeAudioSpectrumStrokePath(width, height, pixelScaleX, pixelScaleY, style, values, stroke);
  if (path.empty()) {
    return;
  }

  const float safePixelScaleX = std::max(0.001F, pixelScaleX);
  const float safePixelScaleY = std::max(0.001F, pixelScaleY);
  const bool horizontal = style.orientation == AudioSpectrumOrientation::Horizontal;
  const float crossPixelScale = horizontal ? safePixelScaleY : safePixelScaleX;
  const float radius = std::min(stroke.thickness, horizontal ? height : width) * 0.5F;

  m_vertices.clear();
  const std::size_t strokeSize = (path.size() - 1U) * 108U + 1296U;
  m_vertices.reserve(strokeSize);
  auto core = style;
  if (glow) {
    pushGlow(m_vertices, path, horizontal, style.color2, std::clamp(*glow, 0.0F, 1.0F));
    core.color2 = colorAt(style.color2, Color{1.F, 1.F, 1.F, style.color2.a}, 0.35F);
  }
  pushStroke(m_vertices, path, radius, 0.5F / crossPixelScale, horizontal, core);
  drawVertices(surfaceWidth, surfaceHeight, safePixelScaleX, safePixelScaleY, transform, false);
}

void AudioSpectrumProgram::drawVertices(
    float surfaceWidth,
    float surfaceHeight,
    float pixelScaleX,
    float pixelScaleY,
    const Mat3& transform,
    bool snapToDevice
) const {
  if (m_vertices.empty()) {
    return;
  }

  glUseProgram(m_program.id());
  glUniform2f(m_surfaceSizeLocation, surfaceWidth, surfaceHeight);
  glUniform2f(m_pixelScaleLocation, pixelScaleX, pixelScaleY);
  glUniform1f(m_snapToDeviceLocation, snapToDevice ? 1.0F : 0.0F);
  glUniformMatrix3fv(m_transformLocation, 1, GL_FALSE, transform.m.data());

  constexpr auto kStride = static_cast<GLsizei>(sizeof(GLfloat) * 6U);
  const auto posAttr = static_cast<GLuint>(m_positionLocation);
  const auto colorAttr = static_cast<GLuint>(m_colorLocation);
  glVertexAttribPointer(posAttr, 2, GL_FLOAT, GL_FALSE, kStride, m_vertices.data());
  glVertexAttribPointer(colorAttr, 4, GL_FLOAT, GL_FALSE, kStride, m_vertices.data() + 2);
  glEnableVertexAttribArray(posAttr);
  glEnableVertexAttribArray(colorAttr);
  glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(m_vertices.size() / 6U));
  glDisableVertexAttribArray(colorAttr);
  glDisableVertexAttribArray(posAttr);
}
