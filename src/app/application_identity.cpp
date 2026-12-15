#include "app/application_identity.h"

#include "core/files/resource_paths.h"

#include <utility>

namespace {
  ApplicationRuntimeIdentity s_identity{};
}

void setApplicationRuntimeIdentity(ApplicationRuntimeIdentity identity) {
  paths::setPrivateAssets(identity.privateAssetsDirectory, identity.privateAssetMarkers);
  s_identity = std::move(identity);
}

const ApplicationRuntimeIdentity& applicationIdentity() noexcept { return s_identity; }
