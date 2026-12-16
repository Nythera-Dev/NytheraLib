#include "render/scene/awakening_glyph_node.h"

#include "render/core/texture_manager.h"

#include <algorithm>
#include <array>
#include <cairo.h>
#include <cmath>
#include <memory>
#include <numbers>
#include <span>
#include <utility>
#include <vector>

namespace {

  struct Point {
    double x = 0;
    double y = 0;

    Point operator+(Point other) const { return {x + other.x, y + other.y}; }
    Point operator-(Point other) const { return {x - other.x, y - other.y}; }
    constexpr Point operator*(double factor) const { return {x * factor, y * factor}; }
  };

  struct Command {
    char type;
    Point control1;
    Point control2;
    Point end;
  };

#include "awakening_glyph_data.inc"

  constexpr Point kCenter = kViewBox * .5;
  constexpr std::array kSubpaths{
      std::pair{0, 100},
      std::pair{102, 113},
      std::pair{115, 129},
      std::pair{131, 144},
      std::pair{146, 160}
  };

  struct Segment {
    Point start;
    Command command;
  };

  using Contour = std::vector<Segment>;

  Point mix(Point a, Point b, double t) { return a + (b - a) * t; }

  double distance(Point a, Point b) { return std::hypot(a.x - b.x, a.y - b.y); }
  double unit(double value) { return std::clamp(value, 0.0, 1.0); }
  double smooth(double value) { return value * value * (3.0 - 2.0 * value); }

  void moveTo(cairo_t* cr, Point p) { cairo_move_to(cr, p.x, p.y); }
  void lineTo(cairo_t* cr, Point p) { cairo_line_to(cr, p.x, p.y); }

  void append(cairo_t* cr, const Command& c) {
    switch (c.type) {
    case 'M':
      moveTo(cr, c.end);
      break;
    case 'L':
      lineTo(cr, c.end);
      break;
    case 'C':
      cairo_curve_to(cr, c.control1.x, c.control1.y, c.control2.x, c.control2.y, c.end.x, c.end.y);
      break;
    default:
      cairo_close_path(cr);
      break;
    }
  }

  void append(cairo_t* cr, const Contour& contour) {
    for (const auto& [start, command] : contour) {
      append(cr, command);
    }
  }

  Contour contour(int from, int to) {
    const auto* const subpath = std::ranges::find_if(kSubpaths, [from](const auto& range) {
      return from >= range.first && from <= range.second;
    });
    const auto [first, last] = *subpath;
    Contour segments;
    for (int index = from; index != to;) {
      const int next = index == last ? first + 1 : index + 1;
      segments.push_back({kCommands[index].end, kCommands[next]});
      index = next == last && to == first ? first : next;
    }
    return segments;
  }

  Segment reversed(const Segment& segment) {
    const auto& [type, control1, control2, end] = segment.command;
    return {end, {type, control2, control1, segment.start}};
  }

  // De Casteljau subdivision retains the actual SVG boundary up to the front.
  Segment prefix(const Segment& segment, double t) {
    const auto [p0, command] = segment;
    const auto [type, p1, p2, p3] = command;
    if (type == 'L') {
      return {p0, {'L', {}, {}, mix(p0, p3, t)}};
    }
    const Point a = mix(p0, p1, t);
    const Point b = mix(p1, p2, t);
    const Point c = mix(p2, p3, t);
    const Point d = mix(a, b, t);
    return {p0, {'C', a, d, mix(d, mix(b, c, t), t)}};
  }

  constexpr std::size_t kCurveSamples = 24;

  struct MeasuredSegment {
    Segment segment;
    double start = 0;
    double end = 0;
    std::size_t steps = 0;
    std::array<double, kCurveSamples + 1> samples{};
  };

  struct Rail {
    std::vector<MeasuredSegment> segments;
    double length = 0;

    explicit Rail(const Contour& contour, bool reverse = false) {
      segments.reserve(contour.size());
      for (std::size_t i = 0; i < contour.size(); ++i) {
        const Segment segment = reverse ? reversed(contour[contour.size() - 1 - i]) : contour[i];
        MeasuredSegment measured{
            .segment = segment,
            .start = length,
            .steps = segment.command.type == 'L' ? 1 : kCurveSamples
        };
        Point last = segment.start;
        for (std::size_t j = 1; j <= measured.steps; ++j) {
          const Point next =
              prefix(segment, static_cast<double>(j) / static_cast<double>(measured.steps))
                  .command.end;
          measured.samples[j] = measured.samples[j - 1] + distance(last, next);
          last = next;
        }
        length += measured.samples[measured.steps];
        measured.end = length;
        segments.push_back(measured);
      }
    }

    struct Front {
      std::size_t whole = 0;
      Segment partial{};
      bool hasPartial = false;
      Point end{};
    };

    Front front(double amount) const {
      const double stop = length * amount;
      Front front{.end = segments.front().segment.start};
      for (const auto& measured : segments) {
        if (stop >= measured.end) {
          ++front.whole;
          front.end = measured.segment.command.end;
          continue;
        }
        if (stop > measured.start) {
          const double local = std::min(stop - measured.start, measured.samples[measured.steps]);
          const auto samples = std::span(measured.samples).first(measured.steps + 1);
          const auto i = std::ranges::lower_bound(samples, local) - samples.begin();
          const auto sampleIndex = static_cast<std::size_t>(i);
          const double part = (local - measured.samples[sampleIndex - 1])
              / (measured.samples[sampleIndex] - measured.samples[sampleIndex - 1]);
          front.partial = prefix(
              measured.segment,
              (static_cast<double>(sampleIndex - 1) + part) / static_cast<double>(measured.steps)
          );
          front.hasPartial = true;
          front.end = front.partial.command.end;
        }
        break;
      }
      return front;
    }
  };

  struct Branch {
    Rail outward;
    Rail inward;
    Point from;
    Point to;
    double start;
    double finish;
    Contour root;
  };

  Branch branch(int from, int tip, int to, double start, double finish, Contour root = {}) {
    return {
        Rail(contour(from, tip)),
        Rail(contour(tip, to), true),
        kCommands[from].end,
        kCommands[to].end,
        start,
        finish,
        std::move(root)
    };
  }

  Branch lowerLeft() {
    // Collapse the fork to its chord in the parent sweep. The fork has its
    // own front and starts once the parent has reached their junction.
    Contour returnEdge = contour(27, 30);
    returnEdge.push_back({kCommands[30].end, {'L', {}, {}, kCommands[37].end}});
    const auto tail = contour(37, 40);
    returnEdge.insert(returnEdge.end(), tail.begin(), tail.end());
    return {
        Rail(contour(23, 27)),
        Rail(returnEdge, true),
        kCommands[23].end,
        kCommands[40].end,
        0,
        .92,
        {}
    };
  }

  const auto& branches() {
    static const std::array branches{
        branch(95, 0, 5, 0, .84),     // Upper point
        branch(8, 12, 19, 0, 1),      // Left sweep
        branch(76, 79, 83, .02, .80), // Left inward hook
        branch(52, 56, 61, 0, 1),     // Right sweep
        branch(61, 65, 68, .02, .86), // Right inward hook
        branch(40, 44, 49, 0, .87),   // Lower point
        lowerLeft(),
        branch(30, 33, 37, .51, .97), // Lower-left fork
        branch(108, 112, 105, .29, .96, contour(105, 108)),
        branch(125, 116, 122, .37, .98, contour(122, 125)),
        branch(133, 138, 142, .36, .97, contour(142, 133)),
        branch(149, 154, 159, .34, .98, contour(159, 149)),
    };
    return branches;
  }

  void appendBody(cairo_t* cr) {
    static const auto segments = std::array{
        contour(5, 8),
        contour(19, 23),
        contour(49, 52),
        contour(68, 76),
        contour(83, 95)
    };
    moveTo(cr, kCommands[5].end);
    append(cr, segments[0]);
    lineTo(cr, kCommands[19].end);
    append(cr, segments[1]);
    lineTo(cr, kCommands[49].end);
    append(cr, segments[2]);
    lineTo(cr, kCommands[61].end);
    lineTo(cr, kCommands[68].end);
    append(cr, segments[3]);
    lineTo(cr, kCommands[83].end);
    append(cr, segments[4]);
    cairo_close_path(cr);
  }

  void appendBranch(cairo_t* cr, const Branch& branch, double growth) {
    const double amount = unit((growth - branch.start) / (branch.finish - branch.start));
    if (amount == 0.0) {
      return;
    }
    const auto a = branch.outward.front(amount);
    const auto b = branch.inward.front(amount);
    moveTo(cr, branch.from);
    for (std::size_t i = 0; i < a.whole; ++i) {
      append(cr, branch.outward.segments[i].segment.command);
    }
    if (a.hasPartial) {
      append(cr, a.partial.command);
    }

    const Point center = mix(a.end, b.end, .5);
    const Point root = mix(branch.from, branch.to, .5);
    const double length = distance(root, center);
    const double bulge =
        std::min(distance(a.end, b.end) * .65, length * .55) * std::min(1.0, (1.0 - amount) * 12.0);
    if (bulge > 0.0) {
      const Point tip = mix(center, root, -bulge / length);
      const Point c1 = mix(a.end, tip, 2.0 / 3.0);
      const Point c2 = mix(b.end, tip, 2.0 / 3.0);
      append(cr, {'C', c1, c2, b.end});
    } else {
      lineTo(cr, b.end);
    }

    if (b.hasPartial) {
      append(cr, reversed(b.partial).command);
    }
    for (std::size_t i = b.whole; i > 0; --i) {
      append(cr, reversed(branch.inward.segments[i - 1].segment).command);
    }
    append(cr, branch.root);
    cairo_close_path(cr);
  }

  void source(cairo_t* cr, Color color) {
    cairo_set_source_rgba(cr, color.r, color.g, color.b, color.a);
  }

  void drawSphere(cairo_t* cr, double radius, double opacity, Color base, Color light, Color rim) {
    const auto shade = std::unique_ptr<cairo_pattern_t, decltype(&cairo_pattern_destroy)>(
        cairo_pattern_create_radial(
            kCenter.x - .32 * radius,
            kCenter.y - .48 * radius,
            0,
            kCenter.x - .32 * radius,
            kCenter.y - .48 * radius,
            1.52 * radius
        ),
        cairo_pattern_destroy
    );
    const auto stop = [&](double offset, Color color) {
      cairo_pattern_add_color_stop_rgba(shade.get(), offset, color.r, color.g, color.b, color.a);
    };
    stop(0, light);
    stop(.52, lerpColor(base, light, .48F));
    stop(1, base);
    cairo_push_group(cr);
    cairo_arc(cr, kCenter.x, kCenter.y, radius, 0, 2.0 * std::numbers::pi);
    cairo_set_source(cr, shade.get());
    cairo_fill_preserve(cr);
    source(cr, rim);
    cairo_set_line_width(cr, 6);
    cairo_stroke(cr);
    cairo_pop_group_to_source(cr);
    cairo_paint_with_alpha(cr, opacity);
  }

} // namespace

void awakening::paintMark(cairo_t* cr, double progress) {
  if (progress <= 0.0) {
    return;
  }
  for (const auto& command : kCommands) {
    append(cr, command);
  }
  if (progress >= 1.0) {
    cairo_fill(cr);
    return;
  }

  cairo_save(cr);
  cairo_clip(cr);
  cairo_save(cr);
  cairo_push_group_with_content(cr, CAIRO_CONTENT_ALPHA);
  appendBody(cr);
  cairo_fill(cr);
  cairo_pop_group_to_source(cr);
  cairo_paint_with_alpha(cr, smooth(unit(progress / .18)));
  cairo_restore(cr);
  for (const auto& branch : branches()) {
    appendBranch(cr, branch, progress);
  }
  cairo_fill_preserve(cr);
  cairo_set_line_width(cr, 2);
  cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);
  cairo_stroke(cr);
  cairo_restore(cr);
}

AwakeningGlyphNode::AwakeningGlyphNode(bool retainSphere)
    : Node(NodeType::AwakeningGlyph), m_retainSphere(retainSphere) {
  setHitTestVisible(false);
}

AwakeningGlyphNode::~AwakeningGlyphNode() {
  if (m_textures != nullptr) {
    m_textures->unload(m_texture);
  }
}

void AwakeningGlyphNode::setProgress(float progress) {
  if (m_progress != progress) {
    m_progress = progress;
    m_rasterDirty = true;
    markPaintDirty();
  }
}

void AwakeningGlyphNode::setGlyphSize(float size) {
  if (m_glyphSize != size) {
    m_glyphSize = size;
    m_rasterDirty = true;
    markPaintDirty();
  }
}

void AwakeningGlyphNode::setColors(Color accent, Color housing, Color rim) {
  if (m_accent != accent || m_housing != housing || m_rim != rim) {
    m_accent = accent;
    m_housing = housing;
    m_rim = rim;
    m_rasterDirty = true;
    markPaintDirty();
  }
}

void AwakeningGlyphNode::doInvalidateGpuResources(Renderer& /*renderer*/) {
  if (m_textures != nullptr) {
    m_textures->unload(m_texture);
    m_textures = nullptr;
  }
  m_rasterDirty = true;
}

TextureId AwakeningGlyphNode::textureForDraw(TextureManager& textures, float renderScale) const {
  if (width() <= 0 || m_glyphSize <= 0) {
    return {};
  }
  if (m_textures != &textures) {
    if (m_textures != nullptr) {
      m_textures->unload(m_texture);
    }
    m_textures = &textures;
    m_rasterDirty = true;
  }

  // Preview sizes and high-DPI buffers retain their native resolution. Bound
  // the raster allocation if a caller stretches a control across a surface.
  const int size = static_cast<int>(std::clamp(std::ceil(width() * renderScale), 1.0F, 1024.0F));
  const double glyphScale = static_cast<double>(m_glyphSize) / width() * size / kViewBox.x;
  if (m_rasterDirty || size != m_texture.width || glyphScale != m_rasterGlyphScale) {
    if (!rasterize(size, glyphScale)) {
      return {};
    }
    constexpr auto format = TextureDataFormat::Rgba;
    if ((size != m_texture.width
         || !textures.updateSubImage(m_texture, m_pixels.data(), 0, 0, size, size, format))
        && !textures.replace(m_texture, m_pixels.data(), size, size, format)) {
      return {};
    }
    m_rasterGlyphScale = glyphScale;
    m_rasterDirty = false;
  }
  return m_texture.id;
}

bool AwakeningGlyphNode::rasterize(int size, double scale) const {
  const auto surface = std::unique_ptr<cairo_surface_t, decltype(&cairo_surface_destroy)>(
      cairo_image_surface_create(CAIRO_FORMAT_ARGB32, size, size),
      cairo_surface_destroy
  );
  const auto context = std::unique_ptr<cairo_t, decltype(&cairo_destroy)>(
      cairo_create(surface.get()),
      cairo_destroy
  );
  auto* cr = context.get();
  if (cairo_status(cr) != CAIRO_STATUS_SUCCESS) {
    return false;
  }
  cairo_translate(cr, (size - kViewBox.x * scale) * .5, (size - kViewBox.y * scale) * .5);
  cairo_scale(cr, scale, scale);

  constexpr double sphereRadius = 193.0;
  const Color sphereLight = lerpColor(m_rim, m_accent, .24F);
  if (m_retainSphere) {
    const float tint = .12F * m_progress;
    drawSphere(
        cr,
        sphereRadius,
        1.0,
        lerpColor(m_housing, m_accent, tint),
        lerpColor(sphereLight, m_accent, tint),
        m_rim
    );
  } else {
    const double phase = unit(m_progress / .46);
    if (phase < 1.0) {
      drawSphere(
          cr,
          sphereRadius - 24.0 * phase,
          1.0 - smooth(phase),
          m_housing,
          sphereLight,
          m_rim
      );
    }
  }
  if (m_progress > 0.0F) {
    cairo_push_group_with_content(cr, CAIRO_CONTENT_ALPHA);
    cairo_set_source_rgba(cr, 1, 1, 1, 1);
    awakening::paintMark(cr, m_progress);
    const auto mask = std::unique_ptr<cairo_pattern_t, decltype(&cairo_pattern_destroy)>(
        cairo_pop_group(cr),
        cairo_pattern_destroy
    );
    // A soft, palette-derived halo around the revealed silhouette.
    constexpr std::array offsets{
        Point{1, 0},
        Point{-1, 0},
        Point{0, 1},
        Point{0, -1},
        Point{.7, .7},
        Point{-.7, .7},
        Point{.7, -.7},
        Point{-.7, -.7}
    };
    source(cr, withAlpha(m_accent, m_accent.a * .05F));
    for (const Point offset : offsets) {
      cairo_save(cr);
      cairo_translate(cr, offset.x * 24, offset.y * 24);
      cairo_mask(cr, mask.get());
      cairo_restore(cr);
    }
    source(cr, m_accent);
    cairo_mask(cr, mask.get());
  }

  if (cairo_status(cr) != CAIRO_STATUS_SUCCESS) {
    return false;
  }
  cairo_surface_flush(surface.get());
  const auto* data = cairo_image_surface_get_data(surface.get());
  const int stride = cairo_image_surface_get_stride(surface.get());
  m_pixels.resize(static_cast<std::size_t>(size) * static_cast<std::size_t>(size) * 4);
  std::size_t i = 0;
  for (int y = 0; y < size; ++y) {
    const auto* row = reinterpret_cast<const std::uint32_t*>(data + y * stride);
    for (int x = 0; x < size; ++x) {
      // The existing color glyph shader accepts premultiplied RGBA.
      const std::uint32_t pixel = row[x];
      m_pixels[i++] = static_cast<std::uint8_t>(pixel >> 16);
      m_pixels[i++] = static_cast<std::uint8_t>(pixel >> 8);
      m_pixels[i++] = static_cast<std::uint8_t>(pixel);
      m_pixels[i++] = static_cast<std::uint8_t>(pixel >> 24);
    }
  }
  return true;
}
