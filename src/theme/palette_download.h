#pragma once

#include <filesystem>
#include <functional>
#include <string_view>

namespace nythera::theme {

  // The integration completes on the main thread after the current call returns.
  using PaletteDownload = std::function<
      void(std::string_view, const std::filesystem::path&, std::function<void(bool)>)>;

} // namespace nythera::theme
