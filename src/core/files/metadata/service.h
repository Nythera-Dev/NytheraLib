#pragma once

#include "core/files/metadata/capabilities.h"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <variant>
#include <vector>

namespace nythera::files {
  class WorkScheduler;
}

namespace nythera::metadata {

  enum class Role {
    MimeType,
    Title,
    Author,
    Publisher,
    Pages,
    Words,
    Lines,
    PhotoDate,
    ImageDimensions,
    ImageWidth,
    ImageHeight,
    Orientation,
    Album,
    Artist,
    AudioCodec,
    AudioBitrate,
    AudioDuration,
    Genre,
    Year,
    Track,
    AspectRatio,
    VideoAudioCodec,
    VideoBitrate,
    ColourSpace,
    VideoDimensions,
    VideoDuration,
    FrameRate,
    VideoHeight,
    VideoWidth,
    PixelFormat,
    VideoCodec,
    Path,
    Folder,
    Extension,
    Deleted,
    Link,
    Origin,
    Permissions,
    Owner,
    Group,
  };

  using Dimensions = std::pair<int, int>;
  using Value = std::variant<std::string, std::int64_t, double, Dimensions>;
  using Values = std::map<Role, Value>;
  enum class Scope { Never, Local, All };
  enum class Priority { Visible, Prefetch, Sort };

  struct Request {
    std::string location;
    std::string mime;
    std::vector<Role> roles;
    Scope scope = Scope::Local;
    Priority priority = Priority::Visible;
    bool persistent = true;
    std::uint64_t revision = 0;
    bool operator==(const Request&) const = default;
  };

  class Service {
  public:
    using Client = std::uint64_t;
    // An empty selection provides basic file attributes only.
    explicit Service(
        std::filesystem::path cachePath,
        std::shared_ptr<files::WorkScheduler> scheduler = {},
        Extractors extractors = {}
    );
    ~Service();
    Service(const Service&) = delete;
    Service& operator=(const Service&) = delete;

    // Replace this client's demand. Callbacks run only when the owner calls dispatch().
    [[nodiscard]] Client addClient();
    void removeClient(Client client);
    void submit(
        Client client,
        std::vector<Request> requests,
        std::function<void(const Request&, Values)> callback
    );
    void dispatch();
    void clearCache();
    struct CacheInfo {
      std::uintmax_t bytes = 0;
      bool complete = true;
    };
    void setCacheBudget(std::int64_t bytes);
    // Completion runs on the cache worker.
    void requestCacheInfo(bool clear, std::function<void(CacheInfo)> callback);

  private:
    struct State;
    std::shared_ptr<State> m_state;
  };
} // namespace nythera::metadata
