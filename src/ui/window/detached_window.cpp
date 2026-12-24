#include "ui/window/detached_window.h"

#include "core/deferred_call.h"
#include "core/ui_phase.h"
#include "render/scene/input_area.h"
#include "render/scene/node.h"
#include "ui/controls/button.h"
#include "ui/controls/flex.h"
#include "ui/controls/label.h"
#include "ui/controls/separator.h"
#include "ui/scroll_into_view.h"
#include "ui/settings_layout.h"
#include "ui/tooltip/tooltip_manager.h"
#include "ui/typography.h"
#include "wayland/text_input_service.h"
#include "wayland/wayland_connection.h"

#include <cmath>
#include <linux/input-event-codes.h>
#include <utility>

namespace ui {

  namespace {
    constexpr auto kDoubleClickInterval = std::chrono::milliseconds(400);
    constexpr float kDoubleClickMaxDelta = 6.0F;
    constexpr float kStandardFooterGap = 8.0F;
  } // namespace

  DetachedWindowFooter::DetachedWindowFooter(bool showStatusLabel) {
    setDirection(FlexDirection::Vertical);
    setAlign(FlexAlign::Stretch);
    setGap(kStandardFooterGap);

    auto divider = std::make_unique<Separator>();
    divider->setOrientation(SeparatorOrientation::HorizontalRule);
    divider->setColor(colorSpecFromRole(ColorRole::OutlineVariant));
    m_separator = divider.get();
    addChild(std::move(divider));

    auto row = std::make_unique<Flex>();
    row->setDirection(FlexDirection::Horizontal);
    row->setJustify(FlexJustify::End);
    row->setAlign(FlexAlign::Center);
    row->setGap(kStandardFooterGap);

    if (showStatusLabel) {
      auto status = std::make_unique<Label>();
      status->setFontSize(Style::fontSizeBody * 0.85F);
      status->setColor(colorSpecFromRole(ColorRole::OnSurfaceVariant));
      status->setFlexGrow(1.0F);
      status->setMaxLines(1);
      status->setEllipsize(TextEllipsize::End);
      m_statusLabel = status.get();
      row->addChild(std::move(status));
    }

    m_actionRow = row.get();
    addChild(std::move(row));
  }

  DetachedWindowFooter::~DetachedWindowFooter() { releaseNonOwningActions(); }

  void DetachedWindowFooter::clearActions() {
    if (m_actionRow == nullptr) {
      return;
    }
    releaseNonOwningActions();
    if (m_ownedActions != nullptr) {
      (void)m_actionRow->removeChild(m_ownedActions);
      m_ownedActions = nullptr;
    }
  }

  void DetachedWindowFooter::setActions(std::unique_ptr<Node> actions) {
    clearActions();
    if (m_actionRow != nullptr && actions != nullptr) {
      m_ownedActions = m_actionRow->addChild(std::move(actions));
    }
  }

  void DetachedWindowFooter::setActionsNonOwning(Node* actions) {
    if (m_nonOwningActions == actions && m_ownedActions == nullptr) {
      return;
    }
    clearActions();
    if (m_actionRow != nullptr && actions != nullptr) {
      // Mounted non-owningly; releaseNonOwningActions() removes and releases before destruction.
      (void)m_actionRow->addChild(std::unique_ptr<Node>(actions));
      m_nonOwningActions = actions;
    }
  }

  void DetachedWindowFooter::releaseNonOwningActions() {
    if (m_actionRow != nullptr && m_nonOwningActions != nullptr) {
      (void)m_actionRow->removeChild(m_nonOwningActions).release();
      m_nonOwningActions = nullptr;
    }
  }

  bool isPointInDetachedHeader(std::span<Node* const> headerNodes, float sceneX, float sceneY) {
    if (sceneY < 0.0F) {
      return false;
    }
    for (Node* node : headerNodes) {
      if (node == nullptr || !node->visible() || node->width() <= 0.0F || node->height() <= 0.0F) {
        continue;
      }
      float left = 0.0F;
      float top = 0.0F;
      float right = 0.0F;
      float bottom = 0.0F;
      Node::mapToScene(node, 0.0F, 0.0F, left, top);
      Node::mapToScene(node, node->width(), node->height(), right, bottom);
      if (sceneX >= left && sceneX < right && sceneY < bottom) {
        return true;
      }
    }
    return false;
  }

  DetachedWindow::DetachedWindow(
      WaylandConnection& wayland,
      RenderContext& render,
      TextInputService& textInput,
      ToplevelSurface& parent,
      AnimationManager& animations,
      DetachedWindowConfig config
  )
      : DetachedWindow(wayland, render, std::move(config), &parent, &textInput, &animations) {}

  DetachedWindow::DetachedWindow(
      WaylandConnection& wayland,
      RenderContext& render,
      DetachedWindowConfig config,
      ToplevelSurface* parent,
      TextInputService* textInput,
      AnimationManager* animations
  )
      : m_wayland(wayland),
        m_render(render),
        m_textInput(textInput != nullptr ? textInput : wayland.textInputService()),
        m_parent(parent),
        m_animations(animations != nullptr ? *animations : m_ownedAnimations),
        m_config(std::move(config)),
        m_dropdown(wayland, render) {
    configureInputCallbacks();
  }

  DetachedWindow::~DetachedWindow() {
    m_alive.reset();
    shutdown();
  }

  void DetachedWindow::configureInputCallbacks() {
    m_input.setCursorShapeCallback([this](std::uint32_t serial, std::uint32_t shape) {
      m_wayland.setCursorShape(serial, shape);
    });
    if (m_config.autoScrollFocusedIntoView) {
      m_input.setFocusChangeCallback([](InputArea*, InputArea* next) {
        if (next == nullptr) {
          return;
        }
        if (auto* scroll = findEnclosingScrollView(next)) {
          scrollNodeIntoScrollView(*scroll, nullptr, *next, Style::spaceSm);
        }
      });
    }
    if (m_config.enableTooltips) {
      m_input.setHoverChangeCallback([this](InputArea*, InputArea* next) {
        if (!m_surface) {
          return;
        }
        if (m_tooltipOwned) {
          TooltipManager::instance().forceDestroy();
        }
        m_tooltipOwned = next != nullptr && next->hasTooltip();
        if (m_tooltipOwned) {
          TooltipManager::instance().onHoverChange(
              next,
              m_surface->xdgSurface(),
              m_wayland.outputForSurface(m_surface->wlSurface())
          );
        }
      });
    }
  }

  void DetachedWindow::setHeaderNode(Node* header) {
    m_headerNodes.clear();
    if (header != nullptr) {
      m_headerNodes.push_back(header);
    }
  }

  void DetachedWindow::setHeaderNodes(std::vector<Node*> headers) {
    m_headerNodes = std::move(headers);
  }

  void DetachedWindow::setShadowConfig(const ShadowConfig& config) {
    m_dropdown.setShadowConfig(config);
  }

  void DetachedWindow::keepOpen() {
    if (m_surface) {
      m_surface->keepOpen();
    }
  }

  void DetachedWindow::setCloseCallback(std::function<void()> callback) {
    m_config.onClose = std::move(callback);
  }

  void
  DetachedWindow::setConfigureCallback(std::function<void(std::uint32_t, std::uint32_t)> callback) {
    m_config.onConfigure = std::move(callback);
    if (m_surface) {
      m_surface->setConfigureCallback([this](std::uint32_t w, std::uint32_t h) {
        if (m_config.onConfigure) {
          m_config.onConfigure(w, h);
        }
        requestLayout();
      });
    }
  }

  void DetachedWindow::setSurfaceForTesting(std::unique_ptr<DetachedWindowHost> surface) {
    m_surface = std::move(surface);
    if (m_surface && m_root != nullptr) {
      m_input.setSceneRoot(m_root);
      m_surface->setSceneRoot(m_root);
    }
  }

  void DetachedWindow::setRefreshCallback(std::function<void(Renderer*)> callback) {
    m_config.onRefresh = std::move(callback);
  }

  void
  DetachedWindow::setBeforeLayoutCallback(std::function<void(Renderer&, float, float)> callback) {
    m_config.beforeLayout = std::move(callback);
  }

  void DetachedWindow::setLayoutCallback(std::function<void(Renderer&, float, float)> callback) {
    m_config.onLayout = std::move(callback);
  }

  void DetachedWindow::setBeforePointerCallback(std::function<bool(const PointerEvent&)> callback) {
    m_config.beforePointerEvent = std::move(callback);
  }

  void DetachedWindow::setBeforeKeyCallback(std::function<bool(const KeyboardEvent&)> callback) {
    m_config.beforeKeyEvent = std::move(callback);
  }

  void DetachedWindow::setTitle(std::string title) {
    m_config.title = std::move(title);
    if (m_surface) {
      m_surface->setTitle(m_config.title);
    }
    if (m_standardTitleLabel != nullptr) {
      m_standardTitleLabel->setText(m_config.title);
    }
    if (m_standardCloseButton != nullptr) {
      m_standardCloseButton->setTooltip(
          m_config.title.empty() ? "Close" : "Close " + m_config.title
      );
    }
  }

  void DetachedWindow::setFooterContent(Node* actions) {
    m_mountedFooter = actions;
    if (m_standardFooter != nullptr) {
      m_standardFooter->setActionsNonOwning(actions);
      const bool visible = m_config.showStandardFooter || actions != nullptr;
      m_standardFooter->setVisible(visible);
      m_standardFooter->setParticipatesInLayout(visible);
    }
  }

  void DetachedWindow::setFooterStatusText(std::string_view text) {
    if (m_standardFooter != nullptr && m_standardFooter->statusLabel() != nullptr) {
      m_standardFooter->statusLabel()->setText(text);
    }
  }

  void DetachedWindow::setTransparencyMode(PanelTransparencyMode mode) {
    m_config.transparencyMode = mode;
    applyFrameVisuals();
    if (m_surface && m_root != nullptr) {
      m_surface->requestUpdate();
    }
  }

  void DetachedWindow::applyFrameVisuals() {
    Flex* target = m_frameRoot
        ? m_frameRoot.get()
        : (m_config.applyFrameSurface ? dynamic_cast<Flex*>(m_root) : nullptr);
    if (target == nullptr) {
      return;
    }
    applyDetachedWindowSurface(
        *target,
        m_config.transparencyMode,
        m_config.padding,
        m_config.scale
    );
    target->setGap(m_config.gap);
    if (m_config.borderColor) {
      target->setBorder(*m_config.borderColor, m_config.borderWidth);
    }
  }

  void DetachedWindow::ensureFrameRoot() {
    if (m_frameRoot) {
      return;
    }
    auto frame = std::make_unique<Flex>();
    frame->setDirection(FlexDirection::Vertical);
    frame->setAlign(FlexAlign::Stretch);
    m_frameRoot = std::move(frame);
    applyFrameVisuals();

    if (m_config.showCornerArtwork || m_config.showStandardHeader) {
      m_cornerArtwork.attach(*m_frameRoot);
    }

    auto header = std::make_unique<Flex>();
    header->setDirection(FlexDirection::Vertical);
    header->setAlign(FlexAlign::Stretch);
    header->setGap(Style::spaceSm);

    auto titleRow = std::make_unique<Flex>();
    titleRow->setDirection(FlexDirection::Horizontal);
    titleRow->setAlign(FlexAlign::Center);
    titleRow->setGap(Style::spaceSm);

    auto title = std::make_unique<Label>();
    title->setText(m_config.title);
    applyTypography(*title, TypographyRole::DialogueTitle, m_config.scale);
    title->setColor(colorSpecFromRole(ColorRole::Primary));
    title->setMaxLines(1);
    title->setEllipsize(TextEllipsize::End);
    title->setFlexGrow(1.0F);
    title->setHitTestVisible(false);
    m_standardTitleLabel = title.get();
    titleRow->addChild(std::move(title));

    auto close = std::make_unique<Button>();
    close->useDialogCloseAction();
    close->setTooltip(m_config.title.empty() ? "Close" : "Close " + m_config.title);
    close->setOnClick([this] {
      if (m_config.onClose) {
        m_config.onClose();
      } else {
        (void)show(nullptr);
      }
    });
    m_standardCloseButton = close.get();
    titleRow->addChild(std::move(close));

    header->addChild(std::move(titleRow));
    header->addChild(std::make_unique<Separator>());
    m_standardHeader = m_frameRoot->addChild(std::move(header));

    if (m_config.showStandardFooter || m_mountedFooter != nullptr) {
      auto footer = std::make_unique<DetachedWindowFooter>(m_config.showFooterStatus);
      m_standardFooter = footer.get();
      if (m_mountedFooter != nullptr) {
        m_standardFooter->setActionsNonOwning(m_mountedFooter);
      }
      m_frameRoot->addChild(std::move(footer));
    }
  }

  void DetachedWindow::releaseMountedContent() {
    if (m_standardFooter != nullptr) {
      m_standardFooter->releaseNonOwningActions();
    }
    if (m_frameRoot && m_mountedContent != nullptr) {
      m_mountedContent->setPopupContext(nullptr);
      (void)m_frameRoot->removeChild(m_mountedContent).release();
      m_mountedContent = nullptr;
    }
  }

  void DetachedWindow::destroyFrameRoot() {
    releaseMountedContent();
    m_cornerArtwork.detach();
    m_standardHeader = nullptr;
    m_standardTitleLabel = nullptr;
    m_standardCloseButton = nullptr;
    m_standardFooter = nullptr;
    m_frameRoot.reset();
  }

  bool DetachedWindow::show(Node* root) {
    if (root == nullptr) {
      m_dropdown.closeSelectDropdown();
      if (m_tooltipOwned) {
        TooltipManager::instance().forceDestroy();
        m_tooltipOwned = false;
      }
      if (m_root != nullptr) {
        m_root->setPopupContext(nullptr);
      }
      releaseMountedContent();
      m_root = nullptr;
      m_resizeRoot = nullptr;
      m_resizeEdges.fill(nullptr);
      m_headerNodes.clear();
      m_wayland.stopKeyRepeat();
      if (m_surface) {
        saveWindowSize();
        m_pointerInside = false;
        m_surface->setSceneRoot(nullptr);
        m_input.setTextInputContext(nullptr, nullptr);
        m_input.pointerLeave();
        m_input.setSceneRoot(nullptr);
        m_closePending = true;
        const auto alive = std::weak_ptr(m_alive);
        DeferredCall::callLater([this, alive] {
          if (alive.expired()) {
            return;
          }
          if (std::exchange(m_closePending, false)) {
            destroyFrameRoot();
            m_surface.reset();
          }
        });
      } else {
        destroyFrameRoot();
      }
      return true;
    }

    const bool sameContent =
        m_config.showStandardHeader ? (m_mountedContent == root) : (m_root == root);
    if (sameContent && m_surface && !m_closePending) {
      m_wayland.activateSurface(m_surface->wlSurface());
      return true;
    }

    m_closePending = false;
    if (!m_surface) {
      auto surface = std::make_unique<DetachedWindowHost>(m_wayland, m_render, m_animations);
      if (!m_config.hazeProfile.empty()) {
        surface->setHazeProfile(m_config.hazeProfile);
      } else {
        surface->setHazeProfile("");
      }
      surface->setClosedCallback([this] {
        if (!m_config.deferClose) {
          if (m_config.onClose) {
            m_config.onClose();
          }
          return;
        }
        const auto alive = std::weak_ptr(m_alive);
        DeferredCall::callLater([this, alive] {
          if (alive.expired()) {
            return;
          }
          if (m_config.onClose) {
            m_config.onClose();
          }
        });
      });
      if (m_config.onConfigure) {
        surface->setConfigureCallback([this](std::uint32_t w, std::uint32_t h) {
          if (m_config.onConfigure) {
            m_config.onConfigure(w, h);
          }
          requestLayout();
        });
      }
      const auto requested = m_config.loadSize ? m_config.loadSize() : std::nullopt;
      const auto [width, height] = requested.value_or(m_config.initialSize);
      const auto [maxW, maxH] = m_config.maximumSize.value_or(WindowSize{0, 0});
      if (!surface->open(
              m_parent,
              ToplevelSurfaceConfig{
                  .width = width,
                  .height = height,
                  .minWidth = m_config.minimumSize.first,
                  .minHeight = m_config.minimumSize.second,
                  .maxWidth = maxW,
                  .maxHeight = maxH,
                  .title = m_config.title,
                  .appId = m_config.appId.c_str(),
                  .enableDecorationNegotiation = true,
                  .decorationPreference = m_config.decorationPreference,
              },
              m_config.fallbackOutputSize.first,
              m_config.fallbackOutputSize.second
          )) {
        return false;
      }
      m_wayland.stopKeyRepeat();
      m_surface = std::move(surface);
      m_surface->setPrepareFrameCallback([this](bool update, bool layout) {
        if (!m_surface || m_root == nullptr) {
          return;
        }
        auto& target = m_surface->renderTarget();
        if (!m_render.makeCurrent(target)) {
          return;
        }
        auto& renderer = target.renderer();
        if (update && m_config.onRefresh) {
          m_config.onRefresh(&renderer);
        }
        if (layout || m_root->layoutDirty()) {
          UiPhaseScope phase(UiPhase::Layout);
          const auto w = static_cast<float>(m_surface->width());
          const auto h = static_cast<float>(m_surface->height());
          if (m_config.beforeLayout) {
            m_config.beforeLayout(renderer, w, h);
          }
          const auto finalW = static_cast<float>(m_surface->width());
          const auto finalH = static_cast<float>(m_surface->height());
          m_root->setPosition(0.0F, 0.0F);
          m_root->setSize(finalW, finalH);
          m_root->layout(renderer);
          if (m_frameRoot && (m_config.showCornerArtwork || m_config.showStandardHeader)) {
            const float footerTop = m_config.cornerArtworkFooterTop
                ? m_config.cornerArtworkFooterTop()
                : ((m_standardFooter != nullptr && m_standardFooter->visible())
                       ? m_standardFooter->artworkTop()
                       : (finalH - m_config.padding));
            m_cornerArtwork.layout(renderer, *m_frameRoot, footerTop);
          }
          if (m_config.onLayout) {
            m_config.onLayout(renderer, finalW, finalH);
          }
          if (m_config.resizable) {
            DetachedWindowHost::layoutResizeEdges(m_resizeEdges, finalW, finalH);
          }
          if (std::exchange(m_focusPending, false)) {
            if (auto* area = firstEditor(*m_root)) {
              m_input.setFocus(area);
            }
          }
          m_input.syncPointerHover();
        }
      });
    }

    Node* activeRoot = root;
    if (m_config.showStandardHeader) {
      ensureFrameRoot();
      if (m_mountedContent != root) {
        releaseMountedContent();
        if (m_standardFooter != nullptr) {
          const auto& children = m_frameRoot->children();
          std::size_t insertIndex = children.size();
          for (std::size_t i = 0; i < children.size(); ++i) {
            if (children[i].get() == m_standardFooter) {
              insertIndex = i;
              break;
            }
          }
          // Mounted non-owningly; releaseMountedContent() removes and releases before destruction.
          (void)m_frameRoot->insertChildAt(insertIndex, std::unique_ptr<Node>(root));
        } else {
          // Mounted non-owningly; releaseMountedContent() removes and releases before destruction.
          m_frameRoot->addChild(std::unique_ptr<Node>(root));
        }
        m_mountedContent = root;
      }
      if (m_standardFooter != nullptr) {
        m_standardFooter->setActionsNonOwning(m_mountedFooter);
        const bool visible = m_config.showStandardFooter || m_mountedFooter != nullptr;
        m_standardFooter->setVisible(visible);
        m_standardFooter->setParticipatesInLayout(visible);
      }
      activeRoot = m_frameRoot.get();
    } else if (m_config.applyFrameSurface) {
      if (auto* flex = dynamic_cast<Flex*>(root)) {
        applyDetachedWindowSurface(
            *flex,
            m_config.transparencyMode,
            m_config.padding,
            m_config.scale
        );
        flex->setGap(m_config.gap);
        if (m_config.borderColor) {
          flex->setBorder(*m_config.borderColor, m_config.borderWidth);
        }
      }
    }

    if (m_root != activeRoot) {
      m_focusPending = m_config.focusFirstEditor;
      m_dropdown.setParent(
          m_surface->xdgSurface(),
          m_surface->wlSurface(),
          m_wayland.outputForSurface(m_surface->wlSurface())
      );
      activeRoot->setPopupContext(&m_dropdown);
      if (m_config.resizable && m_resizeRoot != activeRoot) {
        m_resizeEdges = m_surface->addResizeEdges(*activeRoot);
        m_resizeRoot = activeRoot;
      }
    } else {
      m_focusPending = m_config.focusFirstEditor;
    }

    m_root = activeRoot;
    m_input.setSceneRoot(activeRoot);
    m_surface->setSceneRoot(activeRoot);
    m_input.setTextInputContext(
        m_surface->wlSurface(),
        m_textInput != nullptr ? m_textInput : m_wayland.textInputService()
    );
    m_surface->requestLayout();
    m_surface->requestUpdate();
    return true;
  }

  void DetachedWindow::requestUpdate() {
    if (m_surface && m_root != nullptr) {
      m_surface->requestUpdate();
    }
  }

  void DetachedWindow::requestUpdateOnly() {
    if (m_surface && m_root != nullptr) {
      m_surface->requestUpdateOnly();
    }
  }

  void DetachedWindow::requestLayout() {
    if (m_surface && m_root != nullptr) {
      m_surface->requestLayout();
    }
  }

  bool DetachedWindow::ownsSurface(wl_surface* surface) const noexcept {
    if (surface == nullptr) {
      return false;
    }
    if (m_surface && m_surface->wlSurface() == surface) {
      return true;
    }
    return m_dropdown.isSelectDropdownOpen() && m_dropdown.wlSurface() == surface;
  }

  std::optional<LayerPopupParentContext>
  DetachedWindow::popupContext(wl_surface* surface) const noexcept {
    if (!m_surface || m_surface->wlSurface() != surface) {
      return std::nullopt;
    }
    return LayerPopupParentContext{
        .surface = m_surface->wlSurface(),
        .xdgSurface = m_surface->xdgSurface(),
        .xdgToplevel = m_surface->xdgToplevel(),
        .output = m_wayland.outputForSurface(m_surface->wlSurface()),
        .width = m_surface->width(),
        .height = m_surface->height(),
    };
  }

  bool DetachedWindow::onPopupPointerEvent(const PointerEvent& event) {
    return m_dropdown.onPointerEvent(event);
  }

  bool DetachedWindow::onPopupKeyboardEvent(const KeyboardEvent& event) {
    if (!m_dropdown.isSelectDropdownOpen()) {
      return false;
    }
    m_dropdown.onKeyboardEvent(event);
    return true;
  }

  bool DetachedWindow::isPointInHeader(float sceneX, float sceneY) const {
    if (!m_headerNodes.empty()) {
      return isPointInDetachedHeader(m_headerNodes, sceneX, sceneY);
    }
    if (m_standardHeader != nullptr) {
      return isPointInDetachedHeader(std::span(&m_standardHeader, 1), sceneX, sceneY);
    }
    if (m_root == nullptr) {
      return false;
    }
    for (const auto& child : m_root->children()) {
      if (child->visible() && child->participatesInLayout()) {
        Node* candidate = child.get();
        return isPointInDetachedHeader(std::span(&candidate, 1), sceneX, sceneY);
      }
    }
    return false;
  }

  void DetachedWindow::updateTooltips(const PointerEvent& event, float x, float y) {
    if (!m_config.enableTooltips || !m_surface) {
      return;
    }
    auto& tooltip = TooltipManager::instance();
    if (event.type == PointerEvent::Type::Leave
        || event.type == PointerEvent::Type::Axis
        || (event.type == PointerEvent::Type::Button && event.pressed)) {
      if (m_tooltipOwned) {
        tooltip.forceDestroy();
        m_tooltipOwned = false;
      }
      return;
    }
    if (event.type == PointerEvent::Type::Enter || event.type == PointerEvent::Type::Motion) {
      tooltip.setPointerPosition(x, y);
    }
  }

  bool DetachedWindow::onPointerEvent(const PointerEvent& event) {
    if (!m_surface || m_root == nullptr) {
      return false;
    }
    const bool current = m_surface->wlSurface() == event.surface
        || (event.surface == nullptr && m_wayland.lastPointerSurface() == m_surface->wlSurface());
    if (event.type == PointerEvent::Type::Enter) {
      m_pointerInside = current;
    } else if (event.type == PointerEvent::Type::Leave && m_pointerInside) {
      updateTooltips(event, static_cast<float>(event.sx), static_cast<float>(event.sy));
      dispatchPointer(event);
      m_pointerInside = false;
      return true;
    }

    if (!current && !m_pointerInside) {
      return false;
    }

    const auto sx = static_cast<float>(event.sx);
    const auto sy = static_cast<float>(event.sy);

    if (m_config.beforePointerEvent && m_config.beforePointerEvent(event)) {
      m_surface->requestUpdate();
      return true;
    }

    updateTooltips(event, sx, sy);

    if (event.type == PointerEvent::Type::Button && event.pressed && event.button == BTN_LEFT) {
      if (isPointInHeader(sx, sy) && m_input.inputAreaAt(sx, sy) == nullptr) {
        if (m_config.maximizable) {
          const auto now = std::chrono::steady_clock::now();
          const bool withinTime =
              m_hasHeaderPress && (now - m_lastHeaderPress) <= kDoubleClickInterval;
          const bool withinDistance = std::abs(sx - m_lastHeaderX) <= kDoubleClickMaxDelta
              && std::abs(sy - m_lastHeaderY) <= kDoubleClickMaxDelta;
          if (withinTime && withinDistance) {
            m_hasHeaderPress = false;
            m_input.cancelPointerCapture();
            m_surface->setMaximized(!m_surface->isMaximized());
            return true;
          }
          m_lastHeaderPress = now;
          m_lastHeaderX = sx;
          m_lastHeaderY = sy;
          m_hasHeaderPress = true;
        }
        if (event.serial && m_wayland.seat()) {
          m_input.cancelPointerCapture();
          m_surface->beginMove(event.serial);
          return true;
        }
      }
    }

    dispatchPointer(event);
    m_surface->requestUpdate();
    return true;
  }

  bool DetachedWindow::onKeyboardEvent(const KeyboardEvent& event) {
    if (!m_surface
        || m_root == nullptr
        || m_wayland.lastKeyboardSurface() != m_surface->wlSurface()) {
      return false;
    }
    if (m_config.beforeKeyEvent && m_config.beforeKeyEvent(event)) {
      return true;
    }
    m_input.keyEvent(
        event.sym,
        event.utf32,
        event.modifiers,
        event.pressed,
        event.preedit,
        event.repeat
    );
    return true;
  }

  void DetachedWindow::shutdown() {
    if (m_root != nullptr) {
      saveWindowSize();
      m_root->setPopupContext(nullptr);
    }
    if (m_tooltipOwned) {
      TooltipManager::instance().forceDestroy();
      m_tooltipOwned = false;
    }
    m_dropdown.closeSelectDropdown();
    releaseMountedContent();
    m_root = nullptr;
    m_resizeRoot = nullptr;
    m_resizeEdges.fill(nullptr);
    m_headerNodes.clear();
    m_closePending = false;
    m_pointerInside = false;
    m_input.setTextInputContext(nullptr, nullptr);
    m_input.pointerLeave();
    m_input.setSceneRoot(nullptr);
    destroyFrameRoot();
    if (m_surface) {
      m_surface->setSceneRoot(nullptr);
      m_surface.reset();
    }
  }

  InputArea* DetachedWindow::firstEditor(Node& node) {
    if (!node.visible()) {
      return nullptr;
    }
    if (auto* area = dynamic_cast<InputArea*>(&node);
        area && area->enabled() && area->focusable() && area->textInputClient()) {
      return area;
    }
    for (const auto& child : node.children()) {
      if (auto* area = firstEditor(*child)) {
        return area;
      }
    }
    return nullptr;
  }

  void DetachedWindow::saveWindowSize() {
    if (!m_surface || !m_config.saveSize) {
      return;
    }
    const bool maximized = m_surface->isMaximized();
    const auto w = maximized && m_surface->floatingWidth() > 0 ? m_surface->floatingWidth()
                                                               : m_surface->width();
    const auto h = maximized && m_surface->floatingHeight() > 0 ? m_surface->floatingHeight()
                                                                : m_surface->height();
    if (w >= m_config.minimumSize.first && h >= m_config.minimumSize.second) {
      m_config.saveSize({w, h});
    }
  }

  void DetachedWindow::dispatchPointer(const PointerEvent& event) {
    const auto x = static_cast<float>(event.sx);
    const auto y = static_cast<float>(event.sy);
    switch (event.type) {
    case PointerEvent::Type::Enter:
      m_input.pointerEnter(x, y, event.serial);
      break;
    case PointerEvent::Type::Leave:
      m_input.pointerLeave();
      break;
    case PointerEvent::Type::Motion:
      m_input.pointerMotion(x, y, event.serial);
      break;
    case PointerEvent::Type::Button:
      (void)m_input
          .pointerButton(x, y, event.button, event.pressed, event.serial, event.time, event.touch);
      break;
    case PointerEvent::Type::Axis:
      (void)m_input.pointerAxis(
          x,
          y,
          event.axis,
          event.axisSource,
          event.axisValue,
          event.axisDiscrete,
          event.axisValue120,
          event.axisLines,
          event.axisGestureSerial
      );
      break;
    }
  }

} // namespace ui
