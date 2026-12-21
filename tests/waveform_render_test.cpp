#include "render/backend/gles_render_backend.h"
#include "test_check.h"
#include "ui/visuals/waveform.h"

#include <EGL/eglext.h>
#include <array>
#include <cstdlib>

int main() {
  auto* const display =
      eglGetPlatformDisplay(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, nullptr);
  if (!eglInitialize(display, nullptr, nullptr)) {
    return 77;
  }
  TEST_CHECK(eglBindAPI(EGL_OPENGL_ES_API));
  const EGLint attributes[] = {
      EGL_SURFACE_TYPE,
      EGL_PBUFFER_BIT,
      EGL_RENDERABLE_TYPE,
      EGL_OPENGL_ES2_BIT,
      EGL_RED_SIZE,
      8,
      EGL_GREEN_SIZE,
      8,
      EGL_BLUE_SIZE,
      8,
      EGL_ALPHA_SIZE,
      8,
      EGL_NONE
  };
  EGLConfig config;
  EGLint count = 0;
  TEST_CHECK(eglChooseConfig(display, attributes, &config, 1, &count) && count);
  const EGLint contextAttributes[] = {EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE};
  auto* const context = eglCreateContext(display, config, EGL_NO_CONTEXT, contextAttributes);
  constexpr int width = 8;
  constexpr int height = 8;
  constexpr int barsWidth = 56;
  constexpr int barsHeight = 32;
  constexpr int measuredWidth = barsWidth * 3;
  constexpr int measuredHeight = barsHeight * 3;
  const EGLint surfaceAttributes[] =
      {EGL_WIDTH, measuredWidth, EGL_HEIGHT, measuredHeight, EGL_NONE};
  auto* const surface = eglCreatePbufferSurface(display, config, surfaceAttributes);
  TEST_CHECK(eglMakeCurrent(display, surface, surface, context));
  {
    GlesRenderBackend backend;
    backend.setViewport(width, height);
    backend.setBlendMode(RenderBlendMode::PremultipliedAlpha);
    Waveform waveform;
    // A full-scale bin paired with silence gives 1/sqrt(2) at the draw width.
    constexpr std::array<std::uint16_t, 16>
        amplitudes{0, 0, 0, 65535, 0, 0, 0, 0, 32768, 32768, 32768, 32768, 0, 0, 0, 0};
    waveform.setAmplitudes(amplitudes);
    waveform.setColors(rgba(0, 1, 0, 1), rgba(1, 0, 0, 1));
    waveform.setProgress(0.5F);
    const CustomDrawContext
        draw{.surfaceWidth = width, .surfaceHeight = height, .width = width, .height = height};
    auto capture = [&] {
      backend.clear(rgba(0, 0, 0, 0));
      waveform.draw(backend, draw);
      std::array<std::uint8_t, width * height * 4> pixels{};
      glReadPixels(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
      TEST_CHECK(glGetError() == GL_NO_ERROR);
      return pixels;
    };
    const auto channel = [](const auto& pixels, int x, int y, int component) {
      return pixels[(y * width + x) * 4 + component];
    };
    const auto first = capture();
    TEST_CHECK(channel(first, 1, 0, 3) == 0 && channel(first, 1, 7, 3) == 0);
    TEST_CHECK(std::abs(channel(first, 1, 1, 0) - 211) <= 1);
    TEST_CHECK(channel(first, 1, 1, 0) == channel(first, 1, 6, 0));
    TEST_CHECK(channel(first, 0, 3, 3) == 0 && channel(first, 3, 3, 3) == 0);
    TEST_CHECK(channel(first, 4, 2, 1) == 255 && channel(first, 4, 5, 1) == 255);
    TEST_CHECK(channel(first, 4, 1, 3) == 0 && channel(first, 4, 6, 3) == 0);

    waveform.setProgress(0.75F);
    const auto advanced = capture();
    for (std::size_t i = 3; i < first.size(); i += 4) {
      TEST_CHECK(first[i] == advanced[i]);
    }
    TEST_CHECK(channel(advanced, 4, 3, 0) == 255 && channel(advanced, 4, 3, 1) == 0);

    waveform.setReversed(true);
    const auto reversed = capture();
    for (int y = 0; y < height; ++y) {
      for (int x = 0; x < width; ++x) {
        for (int c = 0; c < 4; ++c) {
          TEST_CHECK(channel(reversed, x, y, c) == channel(advanced, width - 1 - x, y, c));
        }
      }
    }

    waveform.setDisplayGain(0.5F);
    const auto reduced = capture();
    TEST_CHECK(channel(reduced, 6, 0, 3) == 0 && channel(reduced, 6, 3, 3) == 255);

    // Column five covers one unit of silence and two of full-scale signal.
    waveform.setDisplayGain(1.0F);
    waveform.setReversed(false);
    constexpr std::array<std::uint16_t, 3> uneven{0, 0, 65535};
    waveform.setAmplitudes(uneven);
    const auto weighted = capture();
    TEST_CHECK(channel(weighted, 4, 3, 3) == 0);
    TEST_CHECK(std::abs(channel(weighted, 5, 0, 3) - 68) <= 1);
    TEST_CHECK(channel(weighted, 6, 0, 3) == 255);

    backend.setViewport(barsWidth, barsHeight);
    const CustomDrawContext barsDraw{
        .surfaceWidth = barsWidth / 2,
        .surfaceHeight = barsHeight / 2,
        .pixelScaleX = 2.0F,
        .pixelScaleY = 2.0F,
        .width = barsWidth / 2,
        .height = barsHeight / 2,
    };
    constexpr std::array<std::uint16_t, 8>
        barAmplitudes{0, 65535, 16384, 65535, 32768, 65535, 0, 32768};
    waveform.setAmplitudes(barAmplitudes);
    waveform.setProgress(3.0F / 7.0F);
    const auto captureBars = [&] {
      backend.clear(rgba(0, 0, 0, 0));
      waveform.draw(backend, barsDraw);
      std::array<std::uint8_t, barsWidth * barsHeight * 4> pixels{};
      glReadPixels(0, 0, barsWidth, barsHeight, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
      TEST_CHECK(glGetError() == GL_NO_ERROR);
      return pixels;
    };
    const auto barChannel = [](const auto& pixels, int x, int y, int component) {
      return pixels[(y * barsWidth + x) * 4 + component];
    };
    const auto continuous = captureBars();
    waveform.setPresentation(Waveform::Presentation::Bars);
    const auto bars = captureBars();
    constexpr int center = barsHeight / 2;
    TEST_CHECK(barChannel(bars, 3, center, 3) == 0);   // Silence.
    TEST_CHECK(barChannel(bars, 14, center, 3) < 180); // Antialiased gap between two bars.
    TEST_CHECK(barChannel(continuous, 14, center, 3) > 0);
    TEST_CHECK(barChannel(bars, 10, 0, 3) > barChannel(bars, 8, 0, 3));
    TEST_CHECK(barChannel(bars, 10, 0, 3) == barChannel(bars, 10, barsHeight - 1, 3));
    TEST_CHECK(barChannel(bars, 23, center, 0) == 255);
    TEST_CHECK(barChannel(bars, 25, center, 1) == 255); // Colour split inside one bar.

    waveform.setReversed(true);
    const auto reversedBars = captureBars();
    for (int y = 0; y < barsHeight; ++y) {
      for (int x = 0; x < barsWidth; ++x) {
        for (int component = 0; component < 4; ++component) {
          TEST_CHECK(
              barChannel(reversedBars, x, y, component)
              == barChannel(bars, barsWidth - 1 - x, y, component)
          );
        }
      }
    }
    waveform.setReversed(false);
    waveform.setPresentation(Waveform::Presentation::Continuous);
    TEST_CHECK(captureBars() == continuous);

    waveform.setPresentation(Waveform::Presentation::Bars);
    waveform.setDisplayGain(0.88F);
    const auto headroom = captureBars();
    TEST_CHECK(barChannel(headroom, 10, 0, 3) == 0);
    TEST_CHECK(barChannel(headroom, 10, center, 0) == 255);

    const auto alphaAt = [](int x, int y) {
      std::array<std::uint8_t, 4> pixel{};
      glReadPixels(x, y, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, pixel.data());
      TEST_CHECK(glGetError() == GL_NO_ERROR);
      return pixel[3];
    };
    auto fractional = barsDraw;
    fractional.pixelScaleX = 1.25F;
    fractional.pixelScaleY = 1.25F;
    backend.setViewport(35, 20);
    backend.clear(rgba(0, 0, 0, 0));
    waveform.draw(backend, fractional);
    TEST_CHECK(alphaAt(6, 10) == 255 && alphaAt(8, 10) < 180);

    auto measured = barsDraw;
    measured.pixelScaleX = 6.0F;
    measured.pixelScaleY = 6.0F;
    backend.setViewport(measuredWidth, measuredHeight);
    backend.clear(rgba(0, 0, 0, 0));
    waveform.draw(backend, measured);
    constexpr int measuredPitch = measuredWidth / 8;
    const auto measureBar = [&](int index) {
      int coverage = 0;
      for (int x = index * measuredPitch; x < (index + 1) * measuredPitch; ++x) {
        coverage += alphaAt(x, measuredHeight / 2);
      }
      TEST_CHECK(alphaAt(index * measuredPitch, measuredHeight / 2) == 0);
      TEST_CHECK(alphaAt(index * measuredPitch + measuredPitch / 2, measuredHeight / 2) == 255);
      return static_cast<float>(coverage) / 255.0F;
    };
    TEST_CHECK(std::abs(measureBar(1) - 17.5F) < 0.05F);
    TEST_CHECK(std::abs(measureBar(3) - 17.5F) < 0.05F);

    auto narrow = barsDraw;
    narrow.surfaceWidth = narrow.width = 1.0F;
    narrow.pixelScaleX = 1.0F;
    backend.setViewport(1, barsHeight);
    backend.clear(rgba(0, 0, 0, 0));
    waveform.draw(backend, narrow);
    TEST_CHECK(alphaAt(0, center) == 255);
  }
  eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
  eglDestroySurface(display, surface);
  eglDestroyContext(display, context);
  eglTerminate(display);
}
