#pragma once

#include "core/files/metadata/service.h"

#include <algorithm>
#include <gio/gio.h>
#include <string_view>

namespace nythera::metadata {
  struct Source {
    std::string revision;
    std::string drive;
    bool allowed = false;
  };
  Source inspect(const Request& request, GCancellable* cancel);
  struct Extractor {
    std::string_view id;
    bool (*supports)(const std::string& mime);
    void (*read)(
        const std::string&,
        const std::string&,
        const std::vector<Role>&,
        GCancellable*,
        Values&
    );
  };
  Values extract(const Request& request, GCancellable* cancel, const Extractors& extractors);
  inline void positive(Values& out, Role role, std::int64_t value) {
    if (value > 0)
      out.emplace(role, value);
  }
  inline void dimensions(Values& out, Role role, Role width, Role height, int w, int h) {
    positive(out, width, w);
    positive(out, height, h);
    if (w > 0 && h > 0)
      out.emplace(role, Dimensions{w, h});
  }
  inline bool requested(const std::vector<Role>& roles, Role first, Role last) {
    return std::ranges::any_of(roles, [&](auto role) { return role >= first && role <= last; });
  }
  void putText(Values& values, Role role, std::string_view text);
} // namespace nythera::metadata
