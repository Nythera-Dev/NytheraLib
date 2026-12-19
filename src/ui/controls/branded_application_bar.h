#pragma once

#include "ui/controls/application_menu_bar.h"
#include "ui/controls/flex.h"
#include "ui/controls/toolbar_button.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

class Label;
class Node;

namespace ui {

  enum class ApplicationBrandingMode : std::uint8_t { Full, Compact, Off, ApplicationNameOnly };

  struct ApplicationBrandingOption {
    ApplicationBrandingMode mode;
    std::string_view key;
    std::string_view label;
  };

  inline constexpr ApplicationBrandingMode kDefaultApplicationBrandingMode =
      ApplicationBrandingMode::Full;

  inline constexpr std::array<ApplicationBrandingOption, 4> kApplicationBrandingOptions{{
      {ApplicationBrandingMode::Full, "full", "Full wordmark"},
      {ApplicationBrandingMode::ApplicationNameOnly, "app_name", "Application name only"},
      {ApplicationBrandingMode::Compact, "glyph", "Compact (N)"},
      {ApplicationBrandingMode::Off, "off", "Off"},
  }};

  inline constexpr float kBrandedAppBarOpacity = 0.72F;
  inline constexpr float kBrandedAppBarBorderOpacity = 0.38F;
  inline constexpr float kBrandedAppBarMinHeight = 34.0F;
  inline constexpr float kBrandedWordmarkFontSize = 25.0F;
  // The display font's space advance is 360/1000 em at 25 px.
  inline constexpr float kBrandedWordmarkGap = 9.0F;

  [[nodiscard]] std::string_view applicationBrandingModeKey(ApplicationBrandingMode mode) noexcept;
  [[nodiscard]] std::optional<ApplicationBrandingMode>
  parseApplicationBrandingMode(std::string_view value) noexcept;
  [[nodiscard]] std::size_t applicationBrandingModeIndex(ApplicationBrandingMode mode) noexcept;
  [[nodiscard]] std::string_view
  applicationBrandingModeLabel(ApplicationBrandingMode mode) noexcept;

  struct BrandedApplicationBarProps {
    std::string applicationName;
    ApplicationBrandingMode brandingMode = kDefaultApplicationBrandingMode;
  };

  // Shared branded application bar presenting the Nythera wordmark (or compact glyph),
  // optional leading content, spacer, right-aligned application menu slot, and optional
  // trailing content. Applications retain ownership of their name, menus, and persistence.
  class BrandedApplicationBar : public Flex {
  public:
    explicit BrandedApplicationBar(BrandedApplicationBarProps props = {});

    void setApplicationName(std::string_view name);
    void setBrandingMode(ApplicationBrandingMode mode);
    void setBrandingSuppressed(bool suppressed);

    // Inserts a non-layout background node at index 0 (for example, a window-move InputArea),
    // replacing any previously installed background node.
    Node* setBackgroundNode(std::unique_ptr<Node> node);

    Node* addLeadingContent(std::unique_ptr<Node> node);
    Node* addTrailingContent(std::unique_ptr<Node> node);

    void attachMenuBar(
        ApplicationMenuBar& menuBar,
        std::vector<std::string> menuLabels,
        ApplicationMenuBar::OpenCallback onOpen,
        float controlHeight = kToolbarHeight
    );
    Flex& menuSlot();

    [[nodiscard]] const std::string& applicationName() const noexcept { return m_applicationName; }
    [[nodiscard]] ApplicationBrandingMode brandingMode() const noexcept { return m_brandingMode; }
    [[nodiscard]] bool brandingSuppressed() const noexcept { return m_brandingSuppressed; }
    [[nodiscard]] bool brandVisible() const noexcept;

    [[nodiscard]] Flex* brandContainer() const noexcept { return m_brandContainer; }
    [[nodiscard]] Label* brandPrefixLabel() const noexcept { return m_brandPrefixLabel; }
    [[nodiscard]] Label* brandApplicationLabel() const noexcept { return m_brandApplicationLabel; }
    [[nodiscard]] Flex* leadingSlot() const noexcept { return m_leadingSlot; }
    [[nodiscard]] Flex* trailingSlot() const noexcept { return m_trailingSlot; }
    [[nodiscard]] Node* backgroundNode() const noexcept { return m_backgroundNode; }

  private:
    void syncBrandPresentation();

    std::string m_applicationName;
    ApplicationBrandingMode m_brandingMode = kDefaultApplicationBrandingMode;
    bool m_brandingSuppressed = false;

    Node* m_backgroundNode = nullptr;
    Flex* m_brandContainer = nullptr;
    Label* m_brandPrefixLabel = nullptr;
    Label* m_brandApplicationLabel = nullptr;
    Flex* m_leadingSlot = nullptr;
    Flex* m_spacer = nullptr;
    Flex* m_menuSlot = nullptr;
    Flex* m_trailingSlot = nullptr;
  };

} // namespace ui
