#include "core/files/metadata/extract.h"

#include <algorithm>
#include <exiv2/exiv2.hpp>
#include <gdk-pixbuf/gdk-pixbuf.h>
#include <mutex>

namespace nythera::metadata {
  namespace {
    void image(const std::string& path, const std::vector<Role>& roles, Values& out) {
      if (requested(roles, Role::ImageDimensions, Role::ImageHeight)) {
        int width = 0;
        int height = 0;
        if (gdk_pixbuf_get_file_info(path.c_str(), &width, &height))
          dimensions(
              out,
              Role::ImageDimensions,
              Role::ImageWidth,
              Role::ImageHeight,
              width,
              height
          );
      }
      if (!std::ranges::contains(roles, Role::PhotoDate)
          && !std::ranges::contains(roles, Role::Orientation))
        return;
      try {
        static std::mutex xmpMutex;
        static const bool xmpInitialized = Exiv2::XmpParser::initialize(
            [](void* data, bool lock) {
              auto& mutex = *static_cast<std::mutex*>(data);
              if (lock)
                mutex.lock();
              else
                mutex.unlock();
            },
            &xmpMutex
        );
        (void)xmpInitialized;
        auto picture = Exiv2::ImageFactory::open(path);
        if (!picture)
          return;
        picture->readMetadata();
        const auto& exif = picture->exifData();
        for (const auto* key :
             {"Exif.Photo.DateTimeOriginal",
              "Exif.Photo.DateTimeDigitized",
              "Exif.Image.DateTime"}) {
          auto date = exif.findKey(Exiv2::ExifKey(key));
          if (date != exif.end() && date->count() > 0) {
            auto value = date->toString();
            if (value.size() >= 19) {
              value[4] = '-';
              value[7] = '-';
              value[10] = 'T';
              g_autoptr(GTimeZone) utc = g_time_zone_new_utc();
              g_autoptr(GDateTime) dateTime = g_date_time_new_from_iso8601(value.c_str(), utc);
              if (dateTime) {
                // EXIF timestamps usually describe the camera's local wall time.
                out.emplace(Role::PhotoDate, g_date_time_to_unix(dateTime));
                break;
              }
            }
          }
        }
        auto orientation = exif.findKey(Exiv2::ExifKey("Exif.Image.Orientation"));
        if (orientation != exif.end() && orientation->count() > 0)
          positive(out, Role::Orientation, orientation->toInt64());
      } catch (const Exiv2::Error&) {
        // Some image formats carry no EXIF data.
      }
    }

    void extractImage(
        const std::string& path,
        const std::string&,
        const std::vector<Role>& roles,
        GCancellable* cancel,
        Values& out
    ) {
      (void)cancel;
      if (requested(roles, Role::PhotoDate, Role::Orientation))
        image(path, roles, out);
    }

  } // namespace

  const Extractor& imageExtractor() {
    static constexpr Extractor descriptor{
        "image",
        [](const std::string& mime) { return mime.starts_with("image/"); },
        extractImage
    };
    return descriptor;
  }
} // namespace nythera::metadata
