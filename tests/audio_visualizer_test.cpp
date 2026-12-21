#include "render/programs/audio_spectrum_program.h"
#include "ui/visuals/audio_visualizer.h"
#include "ui/visuals/playing_indicator.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <print>
#include <vector>

namespace {
  void require(bool condition, const char* message) {
    if (!condition) {
      std::println(stderr, "{}", message);
      std::exit(1);
    }
  }
} // namespace

int main() {
  PlayingIndicator indicator;
  const auto restingBars = indicator.values();
  require(
      !indicator.hitTestVisible()
          && restingBars.size() == 5
          && std::ranges::all_of(restingBars, [](float level) { return level > 0.0F; }),
      "Playing indicator must remain visible at rest without taking pointer input"
  );
  constexpr std::size_t centre = 2;
  const auto checkProportions = [&](const std::array<float, 5>& bands) {
    indicator.setBands(bands);
    const auto& heights = indicator.values();
    require(
        &*std::ranges::max_element(heights) == &heights[centre],
        "A rim bar overtook the centre bar"
    );
    for (std::size_t i = 0; i < heights.size(); ++i) {
      require(
          std::abs(heights[i] / heights[centre] - restingBars[i] / restingBars[centre]) < 0.001F,
          "Playing indicator changed the resting silhouette during playback"
      );
    }
    return heights[centre] / restingBars[centre];
  };
  const float isolated = checkProportions({0.65F, 0.0F, 0.0F, 0.0F, 0.0F});
  const float moderate = checkProportions({0.5F, 0.45F, 0.4F, 0.35F, 0.3F});
  const float peak = checkProportions({0.9F, 0.8F, 1.0F, 0.7F, 0.8F});
  require(
      isolated >= 1.20F
          && isolated <= 1.30F
          && moderate > 1.0F
          && moderate <= 1.20F
          && peak >= 1.5F
          && peak > moderate,
      "Playing indicator did not reserve stronger growth for a broad peak"
  );
  require(
      checkProportions({1.0F, 1.0F, 1.0F, 1.0F, 1.0F}) <= 1.81F,
      "Playing indicator exceeded the peak height limit"
  );
  indicator.setBands({});
  require(indicator.values() == restingBars, "Silence did not restore the resting indicator");

  AudioVisualizer filled;
  filled.setWave(true);
  filled.setOrientation(AudioSpectrumOrientation::Vertical);
  filled.setMirrored(true);
  AudioVisualizer stroke(AudioSpectrumStroke{.playedWidth = 152.0F});
  require(
      stroke.requestedBands(7) == 7 && filled.requestedBands(7) == 32,
      "Stroke inherited the filled Wave band policy"
  );

  std::vector<float> levels(static_cast<std::size_t>(filled.requestedBands(7)), 0.24F);
  for (std::size_t i = 8; i < 20; ++i) {
    levels[i] = 0.8F;
  }
  filled.setValues(levels);
  stroke.setValues(levels);
  require(
      filled.advance(16.0F, true) && stroke.advance(16.0F, true),
      "Fresh spectrum did not advance"
  );
  require(
      filled.values() == stroke.values() && filled.values().front() < levels.front(),
      "Filled and stroke presentations did not inherit the same display easing"
  );
  require(
      !filled.advance(16.0F, true) && !stroke.advance(16.0F, true),
      "Unchanged input unexpectedly advanced either active display"
  );

  const auto vertical = makeAudioSpectrumWavePath(38, 152, 1, 1, filled.style(), filled.values());
  filled.setOrientation(AudioSpectrumOrientation::Horizontal);
  const auto horizontal = makeAudioSpectrumWavePath(152, 38, 1, 1, filled.style(), filled.values());
  require(
      !vertical.empty() && vertical.size() == horizontal.size(),
      "Wave lost its contour on rotation"
  );
  for (std::size_t i = 0; i < vertical.size(); ++i) {
    require(
        vertical[i].x == horizontal[i].x && vertical[i].y == horizontal[i].y,
        "Orientation changed the wave's logical geometry"
    );
  }

  // The accepted Wave reaches the blurred control value on exact sample knots.
  std::vector<float> impulse(32);
  impulse[12] = 1.0F;
  const auto acceptedKnot = makeAudioSpectrumWavePath(152, 38, 1, 1, stroke.style(), impulse);
  require(
      std::abs(acceptedKnot[48].y - 17.1F) < 0.01F,
      "Filled Wave no longer reaches the accepted height at an exact knot"
  );

  // Equal high magnitudes must still alternate rather than making an upward envelope.
  const AudioSpectrumStroke whole{.playedWidth = 152.0F};
  const std::vector<float> loud(32, 0.8F);
  const auto strong = makeAudioSpectrumStrokePath(152, 38, 1, 1, stroke.style(), loud, whole);
  int crossings = 0;
  int prevSide = 0;
  for (const auto& point : strong) {
    const int side = point.y < 17.0F ? -1 : point.y > 21.0F ? 1 : 0;
    if (side != 0) {
      crossings += static_cast<int>(prevSide != 0 && side != prevSide);
      prevSide = side;
    }
  }
  const auto [low, high] = std::ranges::minmax_element(strong, {}, &Vec2::y);
  require(
      crossings >= 8 && low->y < 8.0F && high->y > 30.0F,
      "Active magnitudes did not produce a visible alternating stroke"
  );

  auto bassAtHead = stroke.style();
  bassAtHead.reversed = true;
  const std::vector<float> distinct{0.75F, 0.25F, 0.5F, 0.125F};
  const auto independent = makeAudioSpectrumStrokePath(152, 38, 1, 1, bassAtHead, distinct, whole);
  std::vector<float> extrema;
  for (std::size_t i = 1; i + 1 < independent.size(); ++i) {
    const float y = independent[i].y;
    if ((y - independent[i - 1].y) * (y - independent[i + 1].y) > 0.0F) {
      extrema.push_back(y - 19.0F);
    }
  }
  require(
      extrema == std::vector<float>{-2.0F, 8.0F, -4.0F, 12.0F},
      "Stroke interpolation lost independent signed linear bar heights"
  );

  // A single bass transient must survive reduction to fewer points. Silent
  // neighbours must stay on the rail and the last knot must retain full travel.
  std::vector<float> bass(32);
  bass.front() = 0.5F;
  const auto transient = makeAudioSpectrumStrokePath(152, 38, 1, 1, bassAtHead, bass, whole);
  require(
      std::ranges::max(transient, {}, &Vec2::y).y == 27.0F
          && std::ranges::all_of(
              transient,
              [](const Vec2& point) {
                return point.y >= 19.0F && (point.x > 120.0F || point.y == 19.0F);
              }
          ),
      "An isolated bass peak was attenuated or spread into adjacent silent ranges"
  );

  // With the input frozen, the beginning of a track must reveal a suffix
  // of the full path, even across former band-count boundaries.
  const auto reference =
      makeAudioSpectrumStrokePath(220, 38, 1.25F, 1.25F, bassAtHead, levels, whole);
  require(
      makeAudioSpectrumStrokePath(220, 38, 1.25F, 1.25F, bassAtHead, levels, {}).empty(),
      "The pulse appeared before playback started"
  );
  for (int step = 1; step <= 640; ++step) {
    const float played = static_cast<float>(step) * 0.25F;
    const auto path = makeAudioSpectrumStrokePath(
        220,
        38,
        1.25F,
        1.25F,
        bassAtHead,
        levels,
        {.playedWidth = played}
    );
    require(
        path.size() >= 2 && path.front().x == 0 && path.back().x == played && path.back().y == 19,
        "Revealing a partial pulse moved a playback boundary"
    );
    const float cut = whole.playedWidth - played;
    const auto first = std::ranges::upper_bound(reference, cut, {}, &Vec2::x);
    require(
        path.size() == 1U + static_cast<std::size_t>(reference.end() - first),
        "Revealing a new peak redistributed the contour"
    );
    if (first != reference.begin()) {
      const auto& a = *(first - 1);
      const float edge = std::lerp(a.y, first->y, (cut - a.x) / (first->x - a.x));
      require(std::abs(path.front().y - edge) < 0.001F, "Pulse jumped at the reveal edge");
    }
    for (std::size_t i = 1; i < path.size(); ++i) {
      const auto& point = first[static_cast<std::ptrdiff_t>(i - 1)];
      require(
          path[i].x > path[i - 1].x
              && std::abs(path[i].x + cut - point.x) < 0.001F
              && path[i].y == point.y,
          "An existing peak moved relative to the playhead"
      );
    }
  }

  const AudioSpectrumStroke config{.playedWidth = 180.0F};
  const auto active =
      makeAudioSpectrumStrokePath(220, 38, 1, 1, stroke.style(), stroke.values(), config);
  stroke.clearValues();
  const auto rest =
      makeAudioSpectrumStrokePath(220, 38, 1, 1, stroke.style(), stroke.values(), config);
  require(!rest.empty() && !active.empty(), "The trail disappeared on playback or reset");
  const std::vector<float> silence(32);
  const auto silent = makeAudioSpectrumStrokePath(220, 38, 1, 1, stroke.style(), silence, config);
  require(
      rest.size() == silent.size()
          && std::ranges::equal(
              rest,
              silent,
              [](const Vec2& first, const Vec2& second) {
                return first.x == second.x && first.y == second.y;
              }
          ),
      "Silent playback changed the resting stroke"
  );
  require(
      rest.front().x == 0
          && rest.front().y == 19
          && rest.back().x == config.playedWidth
          && rest.back().y == 19
          && active.back().x == config.playedWidth
          && active.back().y == 19,
      "The shared stroke detached from the track or playhead"
  );
  require(
      std::ranges::any_of(rest, [](const Vec2& point) { return std::abs(point.y - 19) > 2; }),
      "Clearing the visualiser removed the stationary pulse"
  );
  require(
      std::ranges::all_of(
          active,
          [](const Vec2& point) { return point.y >= 2.5F && point.y <= 35.5F; }
      ),
      "The stroke's centreline exceeded the travel available for a 5-pixel stroke"
  );
}
