#pragma once

#include "ui/controls/label.h"

#include <glib.h>
#include <string>
#include <string_view>

namespace filemanager {
  inline void setFileEntryName(Label& label, std::string_view name, bool symlink) {
    label.setUseMarkup(symlink);
    if (symlink) {
      g_autofree gchar* escaped =
          g_markup_escape_text(name.data(), static_cast<gssize>(name.size()));
      label.setText(std::string("<i>") + escaped + "</i>");
    } else {
      label.setText(name);
    }
  }

  inline bool isHiddenFileName(const std::string& name) {
    return !name.empty() && name.front() == '.';
  }

  constexpr float fileEntryIconNameAlpha(
      bool hidden,
      bool selected,
      bool hovered,
      bool disabled,
      bool cut = false
  ) {
    return cut ? 0.5F : (disabled ? 0.55F : (hidden && !selected && !hovered ? 0.78F : 1.0F));
  }
} // namespace filemanager
