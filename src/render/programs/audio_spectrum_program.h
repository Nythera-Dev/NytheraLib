#pragma once

#include "render/core/mat3.h"
#include "render/core/shader_program.h"

#include <GLES2/gl2.h>
#include <optional>
#include <span>
#include <vector>

struct AudioSpectrumStyle;

struct AudioSpectrumStroke;

// The filled wave's primary top edge. Coordinates use main and cross axes.
[[nodiscard]] std::vector<Vec2> makeAudioSpectrumWavePath(
    float width,
    float height,
    float pixelScaleX,
    float pixelScaleY,
    const AudioSpectrumStyle& style,
    std::span<const float> values
);

// The renderer's stroke centerline. x is the main axis, y is the cross axis;
// empty means there is no played trail. Colors and rounding are applied on draw.
[[nodiscard]] std::vector<Vec2> makeAudioSpectrumStrokePath(
    float width,
    float height,
    float pixelScaleX,
    float pixelScaleY,
    const AudioSpectrumStyle& style,
    std::span<const float> values,
    const AudioSpectrumStroke& stroke
);

class AudioSpectrumProgram {
public:
  AudioSpectrumProgram() = default;
  ~AudioSpectrumProgram() = default;

  AudioSpectrumProgram(const AudioSpectrumProgram&) = delete;
  AudioSpectrumProgram& operator=(const AudioSpectrumProgram&) = delete;

  void ensureInitialized();
  void destroy();
  void abandon() noexcept;

  void draw(
      float surfaceWidth,
      float surfaceHeight,
      float pixelScaleX,
      float pixelScaleY,
      float width,
      float height,
      const AudioSpectrumStyle& style,
      std::span<const float> values,
      const Mat3& transform = Mat3::identity()
  ) const;

  void drawStroke(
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
  ) const;

  void drawStroke(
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
  ) const;

private:
  void drawVertices(
      float surfaceWidth,
      float surfaceHeight,
      float pixelScaleX,
      float pixelScaleY,
      const Mat3& transform,
      bool snapToDevice
  ) const;

  ShaderProgram m_program;
  GLint m_positionLocation = -1;
  GLint m_colorLocation = -1;
  GLint m_surfaceSizeLocation = -1;
  GLint m_pixelScaleLocation = -1;
  GLint m_snapToDeviceLocation = -1;
  GLint m_transformLocation = -1;
  mutable std::vector<GLfloat> m_vertices;
};
