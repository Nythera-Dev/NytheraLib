#include "core/files/metadata/extract.h"

#include <algorithm>
#include <charconv>
#include <exiv2/exiv2.hpp>
#include <gdk-pixbuf/gdk-pixbuf.h>
#include <mutex>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/pixdesc.h>
}

namespace nythera::metadata {
  namespace {
    void positive(Values& out, Role role, std::int64_t value) {
      if (value > 0)
        out.emplace(role, value);
    }
    void dimensions(Values& out, Role role, Role width, Role height, int w, int h) {
      positive(out, width, w);
      positive(out, height, h);
      if (w > 0 && h > 0)
        out.emplace(role, Dimensions{w, h});
    }
    std::string_view tag(const AVDictionary* metadata, const char* key) {
      const auto* entry = av_dict_get(metadata, key, nullptr, 0);
      return entry ? entry->value : "";
    }
    void decimalTag(Values& out, Role role, std::string_view value) {
      if (value.empty())
        return;
      std::int64_t result = 0;
      const auto parsed = std::from_chars(value.data(), value.data() + value.size(), result);
      if (parsed.ec == std::errc{})
        positive(out, role, result);
    }
    bool requested(const std::vector<Role>& roles, Role first, Role last) {
      return std::ranges::any_of(roles, [&](auto role) { return role >= first && role <= last; });
    }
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
  } // namespace

  void extractMedia(
      const std::string& path,
      const std::string& mime,
      const std::vector<Role>& roles,
      GCancellable* cancel,
      Values& out
  ) {
    if (imageMetadataType(mime) && requested(roles, Role::PhotoDate, Role::Orientation)) {
      image(path, roles, out);
      return;
    }
    if (!audiovisualMetadataType(mime) || !requested(roles, Role::Album, Role::VideoCodec))
      return;
    AVFormatContext* context = avformat_alloc_context();
    if (!context)
      return;
    context->interrupt_callback = {
        [](void* arg) -> int {
          return g_cancellable_is_cancelled(static_cast<GCancellable*>(arg));
        },
        cancel
    };
    AVDictionary* options = nullptr;
    av_dict_set(&options, "protocol_whitelist", "file", 0);
    av_dict_set(
        &options,
        "format_whitelist",
        "aac,ac3,aiff,amr,ape,asf,avi,caf,dts,eac3,flac,flv,matroska,webm,mov,mp4,m4a,3gp,3g2,mj2,"
        "mp3,mpeg,mpegts,"
        "ogg,opus,rm,tta,wav,wv,dsf,dtshd,mxf,vc1,h264,hevc,av1,ivf,au,yuv4mpegpipe",
        0
    );
    const int opened = avformat_open_input(&context, path.c_str(), nullptr, &options);
    av_dict_free(&options);
    if (opened < 0)
      return;
    const auto close = [](AVFormatContext* value) { avformat_close_input(&value); };
    const std::unique_ptr<AVFormatContext, decltype(close)> input(context, close);
    avformat_find_stream_info(context, nullptr);
    const int audio = av_find_best_stream(context, AVMEDIA_TYPE_AUDIO, -1, -1, nullptr, 0);
    const int video = av_find_best_stream(context, AVMEDIA_TYPE_VIDEO, -1, -1, nullptr, 0);
    const bool hasVideo = video >= 0
        && !(context->streams[video]->disposition & AV_DISPOSITION_ATTACHED_PIC)
        && !mime.starts_with("audio/");
    if (audio >= 0) {
      const auto* codec = context->streams[audio]->codecpar;
      putText(
          out,
          hasVideo ? Role::VideoAudioCodec : Role::AudioCodec,
          avcodec_get_name(codec->codec_id)
      );
      if (!hasVideo)
        positive(
            out,
            Role::AudioBitrate,
            codec->bit_rate > 0 ? codec->bit_rate : context->bit_rate
        );
    }
    if (context->duration > 0)
      out.emplace(
          hasVideo ? Role::VideoDuration : Role::AudioDuration,
          static_cast<double>(context->duration) / AV_TIME_BASE
      );
    if (!hasVideo) {
      const auto* tags = context->metadata;
      putText(out, Role::Album, tag(tags, "album"));
      putText(out, Role::Artist, tag(tags, "artist"));
      putText(out, Role::Genre, tag(tags, "genre"));
      const auto date = tag(tags, "date");
      decimalTag(out, Role::Year, date.empty() ? tag(tags, "year") : date.substr(0, 4));
      decimalTag(out, Role::Track, tag(tags, "track"));
      return;
    }
    auto* stream = context->streams[video];
    const auto* codec = stream->codecpar;
    positive(out, Role::VideoBitrate, codec->bit_rate > 0 ? codec->bit_rate : context->bit_rate);
    dimensions(
        out,
        Role::VideoDimensions,
        Role::VideoWidth,
        Role::VideoHeight,
        codec->width,
        codec->height
    );
    putText(out, Role::VideoCodec, avcodec_get_name(codec->codec_id));
    if (const auto* space = av_color_space_name(codec->color_space);
        space && codec->color_space != AVCOL_SPC_UNSPECIFIED)
      putText(out, Role::ColourSpace, space);
    if (const auto* pixel = av_get_pix_fmt_name(static_cast<AVPixelFormat>(codec->format)))
      putText(out, Role::PixelFormat, pixel);
    const auto fps = av_guess_frame_rate(context, stream, nullptr);
    if (fps.num > 0 && fps.den > 0)
      out.emplace(Role::FrameRate, av_q2d(fps));
    if (codec->width > 0 && codec->height > 0) {
      const auto ratio = av_guess_sample_aspect_ratio(context, stream, nullptr);
      const double sampleRatio = ratio.num > 0 && ratio.den > 0 ? av_q2d(ratio) : 1.0;
      out.emplace(Role::AspectRatio, sampleRatio * codec->width / codec->height);
    }
  }
} // namespace nythera::metadata
