#pragma once

#include "render/core/renderer.h"
#include "system/icon_resolver.h"
#include "ui/controls/box.h"
#include "ui/controls/glyph.h"
#include "ui/controls/image.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

// Presents themed icons and fallback glyphs without depending on file metadata.
class IconPresentation : public Node {
public:
  IconPresentation() {
    auto glyph = std::make_unique<Glyph>();
    m_glyph = static_cast<Glyph*>(addChild(std::move(glyph)));
    auto image = std::make_unique<Image>();
    image->setFit(ImageFit::Contain);
    m_image = static_cast<Image*>(addChild(std::move(image)));
    m_image->setVisible(false);
    auto emblem = std::make_unique<Box>();
    emblem->setRadius(3.0F);
    m_emblem = static_cast<Box*>(addChild(std::move(emblem)));
    m_emblem->setVisible(false);
    auto emblemGlyph = std::make_unique<Glyph>();
    m_emblemGlyph = static_cast<Glyph*>(addChild(std::move(emblemGlyph)));
    m_emblemGlyph->setVisible(false);
  }

  virtual void setThemedIconNames(std::vector<std::string> names) {
    m_iconNames = std::move(names);
    m_loaded = false;
    markLayoutDirty();
  }

  void setFallbackGlyph(std::string glyph) {
    m_fallbackGlyph = std::move(glyph);
    m_loaded = false;
    markLayoutDirty();
  }

  void setGlyphSize(float size) {
    if (m_size == size)
      return;
    m_size = size;
    m_glyph->setGlyphSize(size);
    markLayoutDirty();
  }
  void setColor(const Color& color) {
    m_color = color;
    m_glyph->setColor(color);
    m_image->setOpacity(color.a);
    m_image->setForegroundTint(
        m_symbolic ? std::optional<ColorSpec>(fixedColorSpec(withAlpha(color, 1.0F))) : std::nullopt
    );
    m_emblem->setOpacity(color.a);
    m_emblemGlyph->setOpacity(color.a);
  }
  void measure(Renderer& renderer) { layout(renderer); }

protected:
  virtual const char* defaultGlyph() const {
    if (!m_iconNames.empty()) {
      if (m_iconNames.front().starts_with("user-trash"))
        return "trash";
      if (m_iconNames.front() == "user-home")
        return "home";
    }
    return "file";
  }

  void setEmblem(std::string glyph, bool error) {
    if (m_emblemName == glyph && m_emblemError == error)
      return;
    m_emblemName = std::move(glyph);
    m_emblemError = error;
    m_loaded = false;
  }

  LayoutSize doMeasure(Renderer&, const LayoutConstraints& constraints) override {
    return constraints.constrain({m_size, m_size});
  }
  void doLayout(Renderer& renderer) override {
    static IconResolver resolver(true);
    const int pixels = std::max(1, static_cast<int>(std::ceil(m_size * renderer.renderScale())));
    const auto generation = IconResolver::themeGeneration();
    const float emblemSize = std::clamp(m_size * 0.48F, 14.0F, 32.0F);
    if (!m_loaded || m_generation != generation || m_pixels != pixels) {
      std::string resolved;
      for (const auto& name : m_iconNames) {
        resolved = resolver.resolve(name, pixels);
        if (!resolved.empty())
          break;
      }
      if (resolved.empty() && m_fallbackGlyph.empty())
        resolved = resolver.resolve("unknown", pixels);
      const bool loaded = !resolved.empty()
          && m_image->setSourceFile(renderer, resolved, static_cast<int>(std::ceil(m_size)));
      m_symbolic = std::filesystem::path(resolved).stem().string().ends_with("-symbolic");
      m_image->setForegroundTint(
          m_symbolic ? std::optional<ColorSpec>(fixedColorSpec(withAlpha(m_color, 1.0F)))
                     : std::nullopt
      );
      if (!loaded)
        m_image->clear(renderer);
      m_image->setVisible(loaded);
      m_glyph->setVisible(!loaded);
      m_glyph->setGlyph(m_fallbackGlyph.empty() ? defaultGlyph() : m_fallbackGlyph);
      m_glyph->setGlyphSize(m_size);
      // Keep the emblem legible over detailed themed artwork.
      m_emblem->setVisible(!m_emblemName.empty());
      m_emblemGlyph->setVisible(!m_emblemName.empty());
      m_emblem->setFill(colorSpecFromRole(
          m_emblemError ? ColorRole::ErrorContainer : ColorRole::SurfaceContainerHigh
      ));
      m_emblem->setBorder(
          colorSpecFromRole(m_emblemError ? ColorRole::Error : ColorRole::OutlineVariant),
          1.0F
      );
      m_emblemGlyph->setColor(
          colorSpecFromRole(m_emblemError ? ColorRole::OnErrorContainer : ColorRole::OnSurface)
      );
      if (!m_emblemName.empty())
        m_emblemGlyph->setGlyph(m_emblemName);
      m_emblemGlyph->setGlyphSize(emblemSize - 2.0F);
      m_loaded = true;
      m_generation = generation;
      m_pixels = pixels;
    }
    setSize(m_size, m_size);
    m_image->setSize(m_size, m_size);
    m_image->layout(renderer);
    m_emblem->setSize(emblemSize, emblemSize);
    m_emblem->setPosition(0.0F, std::max(0.0F, m_size - emblemSize));
    if (m_emblem->visible())
      m_emblem->layout(renderer);
    if (m_emblemGlyph->visible()) {
      m_emblemGlyph->measure(renderer);
      m_emblemGlyph->setPosition(
          (emblemSize - m_emblemGlyph->width()) * 0.5F,
          std::max(0.0F, m_size - emblemSize) + (emblemSize - m_emblemGlyph->height()) * 0.5F
      );
    }
    if (m_glyph->visible()) {
      m_glyph->measure(renderer);
      m_glyph->setPosition((m_size - m_glyph->width()) * 0.5F, (m_size - m_glyph->height()) * 0.5F);
    }
  }
  std::vector<std::string> m_iconNames;
  std::string m_fallbackGlyph;
  bool m_loaded = false;

private:
  Glyph* m_glyph = nullptr;
  Image* m_image = nullptr;
  Box* m_emblem = nullptr;
  Glyph* m_emblemGlyph = nullptr;
  bool m_symbolic = false;
  std::string m_emblemName;
  bool m_emblemError = false;
  Color m_color = rgba(1.0F, 1.0F, 1.0F, 1.0F);
  float m_size = 28.0F;
  int m_pixels = 0;
  std::uint64_t m_generation = 0;
};
