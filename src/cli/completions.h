#pragma once

#include "cli/schema.h"

#include <string>
#include <string_view>

namespace nythera::cli {

  [[nodiscard]] std::string
  generateBash(const Command& root, std::string_view runtimeProviders = {});
  [[nodiscard]] std::string
  generateZsh(const Command& root, std::string_view runtimeProviders = {});
  [[nodiscard]] std::string
  generateFish(const Command& root, std::string_view runtimeProviders = {});

} // namespace nythera::cli
