#pragma once

#include "render/core/renderer.h"
#include "system/icon_resolver.h"
#include "ui/controls/glyph.h"
#include "ui/controls/image.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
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
    image->setAsyncReadyCallback([this] {
      m_loaded = false;
      markLayoutDirty();
    });
    m_image = static_cast<Image*>(addChild(std::move(image)));
    m_image->setVisible(false);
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
    m_emblemGlyph->setOpacity(color.a);
    if (!m_emblemError)
      m_emblemGlyph->setColor(withAlpha(color, 1.0F));
    if (m_emblemImage) {
      m_emblemImage->setOpacity(color.a);
      m_emblemImage->setForegroundTint(fixedColorSpec(withAlpha(color, 1.0F)));
    }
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

  void setEmblem(std::string glyph, bool error, std::string_view imagePath = {}) {
    if (m_emblemName == glyph && m_emblemError == error && m_emblemImagePath == imagePath)
      return;
    m_emblemName = std::move(glyph);
    m_emblemError = error;
    m_emblemImagePath = imagePath;
    m_loaded = false;
  }

  LayoutSize doMeasure(Renderer&, const LayoutConstraints& constraints) override {
    return constraints.constrain({m_size, m_size});
  }
  void doLayout(Renderer& renderer) override {
    static IconResolver resolver(true);
    setSize(m_size, m_size);
    m_image->setSize(m_size, m_size);
    const int pixels = std::max(1, static_cast<int>(std::ceil(m_size * renderer.renderScale())));
    const auto generation = IconResolver::themeGeneration();
    if (!m_loaded || m_generation != generation || m_pixels != pixels) {
      std::string resolved;
      bool loaded = false;
      bool pending = false;
      bool symbolicCandidate = false;
      const auto requestCandidate = [&](const std::string& path, bool async) {
        if (async) {
          return m_image->setSourceFile(
              renderer,
              path,
              ImageSourceOptions{.targetSize = static_cast<int>(std::ceil(m_size))}
          );
        }
        return m_image->setSourceFile(renderer, path, static_cast<int>(std::ceil(m_size)));
      };
      for (const auto& name : m_iconNames) {
        const std::string candidate = resolver.resolve(name, pixels);
        if (candidate.empty())
          continue;
        const bool customImage = name.starts_with('/') || name.starts_with("file://");
        if (requestCandidate(candidate, customImage)) {
          resolved = candidate;
          loaded = true;
          symbolicCandidate = !name.starts_with('/')
              && !name.starts_with("file://")
              && std::filesystem::path(candidate).stem().string().ends_with("-symbolic");
          break;
        }
        if (m_image->loadState() == ImageLoadState::Loading) {
          resolved = candidate;
          pending = true;
          symbolicCandidate = !name.starts_with('/')
              && !name.starts_with("file://")
              && std::filesystem::path(candidate).stem().string().ends_with("-symbolic");
          break;
        }
      }
      if (resolved.empty() && m_fallbackGlyph.empty()) {
        const std::string candidate = resolver.resolve("unknown", pixels);
        if (!candidate.empty()) {
          if (requestCandidate(candidate, false)) {
            resolved = candidate;
            loaded = true;
            symbolicCandidate =
                std::filesystem::path(candidate).stem().string().ends_with("-symbolic");
          } else if (m_image->loadState() == ImageLoadState::Loading) {
            resolved = candidate;
            pending = true;
            symbolicCandidate =
                std::filesystem::path(candidate).stem().string().ends_with("-symbolic");
          }
        }
      }
      m_symbolic = symbolicCandidate;
      m_image->setForegroundTint(
          m_symbolic ? std::optional<ColorSpec>(fixedColorSpec(withAlpha(m_color, 1.0F)))
                     : std::nullopt
      );
      if (!loaded && !pending)
        m_image->clear(renderer);
      m_image->setVisible(loaded || pending);
      m_glyph->setVisible(!loaded);
      m_glyph->setGlyph(m_fallbackGlyph.empty() ? defaultGlyph() : m_fallbackGlyph);
      m_glyph->setGlyphSize(m_size);
      if (!m_emblemName.empty()) {
        m_emblemGlyph->setGlyph(m_emblemName);
        m_emblemGlyph->setColor(
            m_emblemError ? colorSpecFromRole(ColorRole::Error)
                          : fixedColorSpec(withAlpha(m_color, 1.0F))
        );
      }
      m_loaded = true;
      m_generation = generation;
      m_pixels = pixels;
    }
    m_image->layout(renderer);
    if (m_emblemName.empty()) {
      m_emblemGlyph->setVisible(false);
      if (m_emblemImage)
        m_emblemImage->setVisible(false);
    } else {
      const float emblemSize = std::round(std::clamp(m_size * 0.38F, 7.0F, 12.0F));
      const float emblemY = std::round(std::max(0.0F, m_size - emblemSize));
      const bool imageReady = layoutEmblemImage(renderer, emblemSize, emblemY);
      m_emblemGlyph->setVisible(!imageReady);
      if (!imageReady) {
        m_emblemGlyph->setGlyphSize(emblemSize);
        m_emblemGlyph->arrange(renderer, {0.0F, emblemY, emblemSize, emblemSize});
      }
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
  bool layoutEmblemImage(Renderer& renderer, float size, float y) {
    if (m_emblemImagePath.empty()) {
      if (m_emblemImage)
        m_emblemImage->setVisible(false);
      return false;
    }
    if (!m_emblemImage) {
      auto image = std::make_unique<Image>();
      image->setFit(ImageFit::Contain);
      image->setOpacity(m_color.a);
      image->setForegroundTint(fixedColorSpec(withAlpha(m_color, 1.0F)));
      image->setAsyncReadyCallback([this] { markLayoutDirty(); });
      m_emblemImage = static_cast<Image*>(addChild(std::move(image)));
    }
    m_emblemImage->setSize(size, size);
    m_emblemImage->setPosition(0.0F, y);
    const bool ready = m_emblemImage->setSourceFile(
        renderer,
        m_emblemImagePath,
        ImageSourceOptions{.targetSize = std::max(1, static_cast<int>(std::round(size)))}
    );
    m_emblemImage->setVisible(ready);
    return ready;
  }

  Glyph* m_glyph = nullptr;
  Image* m_image = nullptr;
  Glyph* m_emblemGlyph = nullptr;
  Image* m_emblemImage = nullptr;
  bool m_symbolic = false;
  std::string m_emblemName;
  std::string m_emblemImagePath;
  bool m_emblemError = false;
  Color m_color = rgba(1.0F, 1.0F, 1.0F, 1.0F);
  float m_size = 28.0F;
  int m_pixels = 0;
  std::uint64_t m_generation = 0;
};
