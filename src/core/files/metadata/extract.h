#pragma once

#include "core/files/metadata/service.h"

#include <gio/gio.h>

namespace nythera::metadata {
  struct Source {
    std::string revision;
    std::string drive;
    bool allowed = false;
  };
  Source inspect(const Request& request, GCancellable* cancel);
  Values extract(const Request& request, GCancellable* cancel);
  enum class DocumentMetadataType { Unsupported, Pdf, Office, Text };
  DocumentMetadataType documentMetadataType(const std::string& mime);
  inline bool imageMetadataType(std::string_view mime) { return mime.starts_with("image/"); }
  inline bool audiovisualMetadataType(std::string_view mime) {
    return mime.starts_with("audio/") || mime.starts_with("video/");
  }
  void extractDocument(
      const std::string& path,
      const std::string& mime,
      const std::vector<Role>& roles,
      GCancellable* cancel,
      Values& out
  );
  void extractMedia(
      const std::string& path,
      const std::string& mime,
      const std::vector<Role>& roles,
      GCancellable* cancel,
      Values& out
  );
  void putText(Values& values, Role role, std::string_view text);
} // namespace nythera::metadata
