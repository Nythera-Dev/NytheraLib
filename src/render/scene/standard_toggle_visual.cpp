#include "render/scene/standard_toggle_visual.h"

#include "render/core/texture_manager.h"
#include "ui/palette.h"

#include <algorithm>
#include <cairo.h>
#include <cmath>
#include <memory>
#include <numbers>

namespace {
  constexpr double kRadius = 15;
  constexpr double kPi = std::numbers::pi;

  void housingPath(cairo_t* cr, double left, double right, double cy) {
    cairo_new_path(cr);
    cairo_arc(cr, left, cy, kRadius, kPi, 1.5 * kPi);
    cairo_arc(cr, right, cy, kRadius, 1.5 * kPi, 2.5 * kPi);
    cairo_arc(cr, left, cy, kRadius, .5 * kPi, kPi);
    cairo_close_path(cr);
  }

  void source(cairo_t* cr, Color color) {
    cairo_set_source_rgba(cr, color.r, color.g, color.b, color.a);
  }

  Color faint(Color color, float alpha) {
    color.a *= alpha;
    return color;
  }

  void paintHousing(
      cairo_t* cr,
      double left,
      double right,
      double cy,
      bool horizontal,
      float progress,
      bool focus
  ) {
    const auto accent = colorForRole(ColorRole::Primary);
    const auto fill = colorForRole(ColorRole::SurfaceContainerLow);
    housingPath(cr, left, right, cy);
    source(cr, lerpColor(fill, lerpColor(fill, accent, .06F), progress));
    cairo_fill_preserve(cr);
    cairo_set_line_width(cr, 1.5);
    source(cr, lerpColor(colorForRole(ColorRole::OutlineVariant), faint(accent, .25F), progress));
    cairo_stroke_preserve(cr);

    if (focus) {
      source(cr, faint(resolveColorSpec(focusRingColorSpec()), .65F));
      cairo_set_line_width(cr, 3.4);
      cairo_stroke_preserve(cr);
    }
    if (progress <= 0.0F) {
      return;
    }

    // The two lit lengths grow together, one along each half of the outline.
    // Distance includes the capsule's straight sections, as in the SVG path.
    if (progress < 1.0F) {
      const double perimeter = 2 * (kPi * kRadius + right - left);
      const double litHalf = perimeter * .5 * progress;
      const double dash[] = {litHalf, perimeter - 2 * litHalf, litHalf, 0};
      cairo_set_dash(cr, dash, 4, 0);
    }
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
    const double stroke = horizontal ? 1.8 : 1.9;
    source(cr, faint(accent, .06F));
    cairo_set_line_width(cr, stroke + 3);
    cairo_stroke_preserve(cr);
    source(cr, faint(accent, .12F));
    cairo_set_line_width(cr, stroke + 1.5);
    cairo_stroke_preserve(cr);
    source(cr, accent);
    cairo_set_line_width(cr, stroke);
    cairo_stroke(cr);
    cairo_set_dash(cr, nullptr, 0, 0);
  }

  void paintThumb(cairo_t* cr, double cx, double cy, bool horizontal, float progress) {
    const double radius = horizontal ? 11 : 7.5;
    const auto shadow = colorForRole(ColorRole::Shadow);
    for (int layer = 2; layer >= 0; --layer) {
      cairo_new_path(cr);
      cairo_arc(cr, cx, cy + 1, radius + layer, 0, 2 * kPi);
      source(cr, faint(shadow, .18F));
      cairo_fill(cr);
    }

    const auto top = colorForRole(ColorRole::SurfaceContainerHighest);
    const auto bottom = colorForRole(ColorRole::SurfaceContainer);
    const auto gradient = std::unique_ptr<cairo_pattern_t, decltype(&cairo_pattern_destroy)>(
        cairo_pattern_create_linear(cx, cy - radius, cx, cy + radius),
        cairo_pattern_destroy
    );
    cairo_pattern_add_color_stop_rgba(gradient.get(), 0, top.r, top.g, top.b, top.a);
    cairo_pattern_add_color_stop_rgba(gradient.get(), 1, bottom.r, bottom.g, bottom.b, bottom.a);
    cairo_new_path(cr);
    cairo_arc(cr, cx, cy, radius, 0, 2 * kPi);
    cairo_set_source(cr, gradient.get());
    cairo_fill_preserve(cr);

    const auto rim = colorForRole(ColorRole::OutlineVariant);
    const auto activeRim = horizontal
        ? lerpColor(rim, colorForRole(ColorRole::OnSurfaceVariant), .3F)
        : faint(colorForRole(ColorRole::Primary), .55F);
    source(cr, lerpColor(rim, activeRim, progress));
    cairo_set_line_width(cr, 1.1);
    cairo_stroke(cr);
  }
} // namespace

StandardToggleVisual::StandardToggleVisual(bool horizontal, LayoutSize size)
    : Node(NodeType::StandardToggleVisual), m_horizontal(horizontal), m_preferredSize(size) {
  setHitTestVisible(false);
}

StandardToggleVisual::~StandardToggleVisual() {
  if (m_textures) {
    m_textures->unload(m_texture);
  }
}

void StandardToggleVisual::setAppearance(float progress, bool showFocus) {
  if (m_progress != progress || m_showFocus != showFocus) {
    m_progress = progress;
    m_showFocus = showFocus;
    refreshPalette();
  }
}

void StandardToggleVisual::refreshPalette() {
  m_dirty = true;
  markPaintDirty();
}

void StandardToggleVisual::doInvalidateGpuResources(Renderer& /*renderer*/) {
  if (m_textures) {
    m_textures->unload(m_texture);
    m_textures = nullptr;
  }
  m_dirty = true;
}

LayoutSize
StandardToggleVisual::doMeasure(Renderer& /*renderer*/, const LayoutConstraints& constraints) {
  return constraints.constrain(m_preferredSize);
}

TextureId StandardToggleVisual::textureForDraw(TextureManager& textures, float renderScale) const {
  if (width() <= 0 || height() <= 0) {
    return {};
  }
  if (m_textures != &textures) {
    if (m_textures) {
      m_textures->unload(m_texture);
    }
    m_textures = &textures;
    m_dirty = true;
  }

  const int pixelWidth =
      static_cast<int>(std::clamp(std::ceil(width() * renderScale), 1.0F, 1024.0F));
  const int pixelHeight =
      static_cast<int>(std::clamp(std::ceil(height() * renderScale), 1.0F, 1024.0F));
  const bool sameSize = pixelWidth == m_texture.width && pixelHeight == m_texture.height;
  if (m_dirty || !sameSize) {
    if (!rasterize(pixelWidth, pixelHeight)) {
      return {};
    }
    constexpr auto format = TextureDataFormat::Rgba;
    if (!(sameSize
          && textures
                 .updateSubImage(m_texture, m_pixels.data(), 0, 0, pixelWidth, pixelHeight, format))
        && !textures.replace(m_texture, m_pixels.data(), pixelWidth, pixelHeight, format)) {
      return {};
    }
    m_dirty = false;
  }
  return m_texture.id;
}

bool StandardToggleVisual::rasterize(int pixelWidth, int pixelHeight) const {
  const auto surface = std::unique_ptr<cairo_surface_t, decltype(&cairo_surface_destroy)>(
      cairo_image_surface_create(CAIRO_FORMAT_ARGB32, pixelWidth, pixelHeight),
      cairo_surface_destroy
  );
  const auto context = std::unique_ptr<cairo_t, decltype(&cairo_destroy)>(
      cairo_create(surface.get()),
      cairo_destroy
  );
  auto* cr = context.get();

  const double viewWidth = m_horizontal ? 66 : 36;
  const double viewHeight = m_horizontal ? 34 : 36;
  const double scale = std::min(width() / viewWidth, height() / viewHeight);
  cairo_scale(
      cr,
      pixelWidth / static_cast<double>(width()),
      pixelHeight / static_cast<double>(height())
  );
  cairo_translate(cr, (width() - viewWidth * scale) * .5, (height() - viewHeight * scale) * .5);
  cairo_scale(cr, scale, scale);

  const double cy = viewHeight * .5;
  paintHousing(
      cr,
      m_horizontal ? 17 : 18,
      m_horizontal ? 49 : 18,
      cy,
      m_horizontal,
      m_progress,
      m_showFocus
  );
  const double cx = m_horizontal ? 17 + 30 * m_progress : 18;
  paintThumb(cr, cx, cy, m_horizontal, m_progress);

  if (cairo_status(cr) != CAIRO_STATUS_SUCCESS) {
    return false;
  }
  cairo_surface_flush(surface.get());
  const auto* data = cairo_image_surface_get_data(surface.get());
  const int stride = cairo_image_surface_get_stride(surface.get());
  m_pixels.resize(static_cast<std::size_t>(pixelWidth) * static_cast<std::size_t>(pixelHeight) * 4);
  std::size_t i = 0;
  for (int y = 0; y < pixelHeight; ++y) {
    const auto* row = reinterpret_cast<const std::uint32_t*>(data + y * stride);
    for (int x = 0; x < pixelWidth; ++x) {
      // Cairo ARGB32 and the color glyph shader both use premultiplied alpha.
      const std::uint32_t pixel = row[x];
      m_pixels[i++] = static_cast<std::uint8_t>(pixel >> 16);
      m_pixels[i++] = static_cast<std::uint8_t>(pixel >> 8);
      m_pixels[i++] = static_cast<std::uint8_t>(pixel);
      m_pixels[i++] = static_cast<std::uint8_t>(pixel >> 24);
    }
  }
  return true;
}
