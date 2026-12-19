#include "ui/controls/branded_application_bar.h"

#include "ui/controls/label.h"
#include "ui/palette.h"
#include "ui/style.h"

#include <utility>

namespace ui {

  namespace {
    [[nodiscard]] std::string toAsciiUpper(std::string input) {
      for (char& ch : input) {
        if (ch >= 'a' && ch <= 'z') {
          ch = static_cast<char>(ch - ('a' - 'A'));
        }
      }
      return input;
    }
  } // namespace

  std::string_view applicationBrandingModeKey(ApplicationBrandingMode mode) noexcept {
    for (const auto& option : kApplicationBrandingOptions) {
      if (option.mode == mode) {
        return option.key;
      }
    }
    return kApplicationBrandingOptions[0].key;
  }

  std::optional<ApplicationBrandingMode>
  parseApplicationBrandingMode(std::string_view value) noexcept {
    for (const auto& option : kApplicationBrandingOptions) {
      if (option.key == value) {
        return option.mode;
      }
    }
    return std::nullopt;
  }

  std::size_t applicationBrandingModeIndex(ApplicationBrandingMode mode) noexcept {
    for (std::size_t index = 0; index < kApplicationBrandingOptions.size(); ++index) {
      if (kApplicationBrandingOptions[index].mode == mode) {
        return index;
      }
    }
    return 0;
  }

  std::string_view applicationBrandingModeLabel(ApplicationBrandingMode mode) noexcept {
    for (const auto& option : kApplicationBrandingOptions) {
      if (option.mode == mode) {
        return option.label;
      }
    }
    return kApplicationBrandingOptions[0].label;
  }

  BrandedApplicationBar::BrandedApplicationBar(BrandedApplicationBarProps props)
      : m_applicationName(toAsciiUpper(std::move(props.applicationName))),
        m_brandingMode(props.brandingMode) {
    setAlign(FlexAlign::Center);
    setGap(Style::spaceSm);
    setMinHeight(kBrandedAppBarMinHeight);
    setPadding(Style::spaceSm, Style::spaceMd);
    setFill(colorSpecFromRole(ColorRole::SurfaceContainerHigh, kBrandedAppBarOpacity));
    setBorder(
        colorSpecFromRole(
            ColorRole::Primary,
            kBrandedAppBarBorderOpacity /* palette-alpha-exception: Muted accent rim for the
                                           shared branded application bar. */
        ),
        Style::borderWidth
    );
    setRadius(Style::scaledRadiusMd(1.0F));

    auto brandContainer = std::make_unique<Flex>();
    brandContainer->setHitTestVisible(false);
    brandContainer->setAlign(FlexAlign::Center);
    brandContainer->setGap(kBrandedWordmarkGap);

    auto prefixLabel = std::make_unique<Label>();
    prefixLabel->setFontSize(kBrandedWordmarkFontSize);
    prefixLabel->setDirectDisplayFont(true);
    prefixLabel->setColor(colorSpecFromRole(ColorRole::OnSurface));
    m_brandPrefixLabel = prefixLabel.get();
    brandContainer->addChild(std::move(prefixLabel));

    auto appLabel = std::make_unique<Label>();
    appLabel->setText(m_applicationName);
    appLabel->setFontSize(kBrandedWordmarkFontSize);
    appLabel->setDirectDisplayFont(true);
    appLabel->setColor(colorSpecFromRole(ColorRole::Primary));
    m_brandApplicationLabel = appLabel.get();
    brandContainer->addChild(std::move(appLabel));

    m_brandContainer = brandContainer.get();
    addChild(std::move(brandContainer));

    auto leadingSlot = std::make_unique<Flex>();
    leadingSlot->setAlign(FlexAlign::Center);
    leadingSlot->setGap(Style::spaceSm);
    leadingSlot->setVisible(false);
    leadingSlot->setParticipatesInLayout(false);
    m_leadingSlot = leadingSlot.get();
    addChild(std::move(leadingSlot));

    auto spacer = std::make_unique<Flex>();
    spacer->setFlexGrow(1.0F);
    spacer->setHitTestVisible(false);
    m_spacer = spacer.get();
    addChild(std::move(spacer));

    auto menuSlot = std::make_unique<Flex>();
    menuSlot->setAlign(FlexAlign::Center);
    menuSlot->setGap(Style::spaceSm);
    menuSlot->setVisible(false);
    menuSlot->setParticipatesInLayout(false);
    m_menuSlot = menuSlot.get();
    addChild(std::move(menuSlot));

    auto trailingSlot = std::make_unique<Flex>();
    trailingSlot->setAlign(FlexAlign::Center);
    trailingSlot->setGap(Style::spaceSm);
    trailingSlot->setVisible(false);
    trailingSlot->setParticipatesInLayout(false);
    m_trailingSlot = trailingSlot.get();
    addChild(std::move(trailingSlot));

    syncBrandPresentation();
  }

  void BrandedApplicationBar::setApplicationName(std::string_view name) {
    m_applicationName = toAsciiUpper(std::string(name));
    if (m_brandApplicationLabel != nullptr) {
      m_brandApplicationLabel->setText(m_applicationName);
    }
    syncBrandPresentation();
  }

  void BrandedApplicationBar::setBrandingMode(ApplicationBrandingMode mode) {
    if (m_brandingMode == mode) {
      return;
    }
    m_brandingMode = mode;
    syncBrandPresentation();
  }

  void BrandedApplicationBar::setBrandingSuppressed(bool suppressed) {
    if (m_brandingSuppressed == suppressed) {
      return;
    }
    m_brandingSuppressed = suppressed;
    syncBrandPresentation();
  }

  Node* BrandedApplicationBar::setBackgroundNode(std::unique_ptr<Node> node) {
    if (m_backgroundNode != nullptr) {
      removeChild(m_backgroundNode);
      m_backgroundNode = nullptr;
    }
    if (!node) {
      return nullptr;
    }
    m_backgroundNode = insertChildAt(0, std::move(node));
    return m_backgroundNode;
  }

  Node* BrandedApplicationBar::addLeadingContent(std::unique_ptr<Node> node) {
    if (!node || m_leadingSlot == nullptr) {
      return nullptr;
    }
    m_leadingSlot->setVisible(true);
    m_leadingSlot->setParticipatesInLayout(true);
    return m_leadingSlot->addChild(std::move(node));
  }

  Node* BrandedApplicationBar::addTrailingContent(std::unique_ptr<Node> node) {
    if (!node || m_trailingSlot == nullptr) {
      return nullptr;
    }
    m_trailingSlot->setVisible(true);
    m_trailingSlot->setParticipatesInLayout(true);
    return m_trailingSlot->addChild(std::move(node));
  }

  void BrandedApplicationBar::attachMenuBar(
      ApplicationMenuBar& menuBar,
      std::vector<std::string> menuLabels,
      ApplicationMenuBar::OpenCallback onOpen,
      float controlHeight
  ) {
    menuBar.attach(menuSlot(), controlHeight, std::move(menuLabels), std::move(onOpen));
  }

  Flex& BrandedApplicationBar::menuSlot() {
    m_menuSlot->setVisible(true);
    m_menuSlot->setParticipatesInLayout(true);
    return *m_menuSlot;
  }

  bool BrandedApplicationBar::brandVisible() const noexcept {
    return m_brandContainer != nullptr && m_brandContainer->visible();
  }

  void BrandedApplicationBar::syncBrandPresentation() {
    const bool showWordmark = m_brandingMode == ApplicationBrandingMode::Full;
    const bool showPrefix = !m_brandingSuppressed
        && (showWordmark || m_brandingMode == ApplicationBrandingMode::Compact);
    const bool showAppName = !m_brandingSuppressed
        && !m_applicationName.empty()
        && (showWordmark || m_brandingMode == ApplicationBrandingMode::ApplicationNameOnly);
    const bool showBrand = showPrefix || showAppName;
    if (m_brandContainer != nullptr) {
      m_brandContainer->setVisible(showBrand);
      m_brandContainer->setParticipatesInLayout(showBrand);
    }
    if (m_brandPrefixLabel != nullptr) {
      m_brandPrefixLabel->setText(showWordmark ? "NYTHERA" : "N"); // i18n:ignore-line
      m_brandPrefixLabel->setVisible(showPrefix);
      m_brandPrefixLabel->setParticipatesInLayout(showPrefix);
    }
    if (m_brandApplicationLabel != nullptr) {
      m_brandApplicationLabel->setVisible(showAppName);
      m_brandApplicationLabel->setParticipatesInLayout(showAppName);
    }
  }

} // namespace ui
