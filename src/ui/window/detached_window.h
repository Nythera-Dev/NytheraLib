#pragma once

#include "config/appearance.h"
#include "render/animation/animation_manager.h"
#include "render/render_context.h"
#include "render/scene/input_dispatcher.h"
#include "ui/controls/flex.h"
#include "ui/controls/select_dropdown_popup.h"
#include "ui/dialogs/dialog_corner_artwork.h"
#include "ui/dialogs/layer_popup_host.h"
#include "ui/palette.h"
#include "ui/style.h"
#include "ui/window/detached_window_host.h"
#include "ui/window/window_size.h"

#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

class Button;
class Label;
class Node;
class Renderer;
class Separator;
class TextInputService;
class ToplevelSurface;
class WaylandConnection;
struct KeyboardEvent;
struct PointerEvent;
struct ShadowConfig;
struct wl_surface;

namespace ui {

  // Returns true if scene coordinates (sceneX, sceneY) lie inside the actual laid-out
  // horizontal bounds of any visible node in `headerNodes`, and vertically at or above
  // its laid-out bottom edge (so outer top surface padding directly above the header
  // also drags the window while content below the header never drags).
  [[nodiscard]] bool
  isPointInDetachedHeader(std::span<Node* const> headerNodes, float sceneX, float sceneY);

  // Shared footer matching Files' authoritative detached window footer layout:
  // top horizontal OutlineVariant separator, 8px spacing, optional leading status label,
  // and right-aligned action row. Applications supply window-specific action buttons while
  // DetachedWindow/DialogCornerArtwork keep bottom-right artwork above artworkTop().
  class DetachedWindowFooter final : public Flex {
  public:
    explicit DetachedWindowFooter(bool showStatusLabel = false);
    ~DetachedWindowFooter() override;

    DetachedWindowFooter(const DetachedWindowFooter&) = delete;
    DetachedWindowFooter& operator=(const DetachedWindowFooter&) = delete;

    // Owning mount for scenes built directly by the application.
    void setActions(std::unique_ptr<Node> actions);

    // Non-owning mount used by DetachedWindow so caller-owned action rows are never double-freed.
    void setActionsNonOwning(Node* actions);
    void releaseNonOwningActions();

    [[nodiscard]] Label* statusLabel() const noexcept { return m_statusLabel; }
    [[nodiscard]] Separator* separator() const noexcept { return m_separator; }
    [[nodiscard]] Flex* actionRow() const noexcept { return m_actionRow; }
    [[nodiscard]] float artworkTop() const noexcept { return y(); }

  private:
    void clearActions();

    Separator* m_separator = nullptr;
    Flex* m_actionRow = nullptr;
    Label* m_statusLabel = nullptr;
    Node* m_ownedActions = nullptr;
    Node* m_nonOwningActions = nullptr;
  };

  struct DetachedWindowConfig {
    std::string title;
    std::string appId;
    WindowSize initialSize{720, 480};
    WindowSize minimumSize{400, 300};
    std::optional<WindowSize> maximumSize;
    WindowSize fallbackOutputSize{1280, 800};
    bool resizable = true;
    bool maximizable = true;
    bool focusFirstEditor = false;
    bool showStandardHeader = false;
    bool showStandardFooter = false;
    bool showFooterStatus = false;
    bool showCornerArtwork = false;
    bool applyFrameSurface = false;
    PanelTransparencyMode transparencyMode = PanelTransparencyMode::Solid;
    float padding = 18.0F;
    float gap = Style::spaceSm;
    float scale = 1.0F;
    std::optional<ColorSpec> borderColor;
    float borderWidth = Style::borderWidth;
    std::string hazeProfile;
    bool enableTooltips = false;
    bool autoScrollFocusedIntoView = true;
    bool deferClose = true;
    ToplevelDecorationPreference decorationPreference = ToplevelDecorationPreference::ClientSide;

    std::function<std::optional<WindowSize>()> loadSize;
    std::function<void(WindowSize)> saveSize;
    std::function<void()> onClose;
    std::function<void(std::uint32_t width, std::uint32_t height)> onConfigure;
    std::function<void(Renderer*)> onRefresh;
    std::function<void(Renderer&, float width, float height)> beforeLayout;
    std::function<void(Renderer&, float width, float height)> onLayout;
    std::function<bool(const PointerEvent&)> beforePointerEvent;
    std::function<bool(const KeyboardEvent&)> beforeKeyEvent;
    std::function<float()> cornerArtworkFooterTop;
  };

  // Shared detached window infrastructure for Nythera applications:
  // owns Wayland toplevel host, AnimationManager (when not supplied), InputDispatcher,
  // SelectDropdownPopup, text input binding, tooltip hover integration, 8-edge resize
  // handles, shared surface/border/header/close/separator/corner-artwork visuals,
  // dynamic laid-out header drag-to-move + double-click maximise/restore,
  // deferred safe close, and geometry persistence hooks.
  class DetachedWindow {
  public:
    DetachedWindow(
        WaylandConnection& wayland,
        RenderContext& render,
        TextInputService& textInput,
        ToplevelSurface& parent,
        AnimationManager& animations,
        DetachedWindowConfig config
    );
    DetachedWindow(
        WaylandConnection& wayland,
        RenderContext& render,
        DetachedWindowConfig config,
        ToplevelSurface* parent = nullptr,
        TextInputService* textInput = nullptr,
        AnimationManager* animations = nullptr
    );
    ~DetachedWindow();

    DetachedWindow(const DetachedWindow&) = delete;
    DetachedWindow& operator=(const DetachedWindow&) = delete;

    // Registers the actual laid-out header node(s) whose bounds act as the draggable
    // title bar region. When empty, falls back to the standard header (if enabled)
    // or the first visible layout-participating child of the active scene root.
    void setHeaderNode(Node* header);
    void setHeaderNodes(std::vector<Node*> headers);

    void setParent(ToplevelSurface* parent) noexcept { m_parent = parent; }
    void setInitialSize(WindowSize size) noexcept { m_config.initialSize = size; }
    void setMinimumSize(WindowSize min) noexcept { m_config.minimumSize = min; }
    void setMaximumSize(std::optional<WindowSize> max) noexcept {
      m_config.maximumSize = std::move(max);
    }
    void setResizable(bool resizable) noexcept { m_config.resizable = resizable; }
    void setMaximizable(bool maximizable) noexcept { m_config.maximizable = maximizable; }
    void setShadowConfig(const ShadowConfig& config);
    void keepOpen();

    void setCloseCallback(std::function<void()> callback);
    void setConfigureCallback(std::function<void(std::uint32_t, std::uint32_t)> callback);
    void setRefreshCallback(std::function<void(Renderer*)> callback);
    void setBeforeLayoutCallback(std::function<void(Renderer&, float, float)> callback);
    void setLayoutCallback(std::function<void(Renderer&, float, float)> callback);
    void setBeforePointerCallback(std::function<bool(const PointerEvent&)> callback);
    void setBeforeKeyCallback(std::function<bool(const KeyboardEvent&)> callback);
    void setTitle(std::string title);
    void setFooterContent(Node* actions);
    void setFooterStatusText(std::string_view text);
    void setTransparencyMode(PanelTransparencyMode mode);

    // Displays `root` in the detached window, or schedules a deferred safe close when null.
    // When `showStandardHeader` is enabled, `root` is mounted non-owningly inside the
    // shared frame (surface + corner artwork + title/close header + separator) and released
    // safely before the frame is destroyed.
    bool show(Node* root);
    void requestUpdate();
    void requestUpdateOnly();
    void requestLayout();
    void shutdown();

    void setSurfaceForTesting(std::unique_ptr<DetachedWindowHost> surface);
    [[nodiscard]] bool isOpen() const noexcept { return m_surface != nullptr; }
    [[nodiscard]] bool isClosePending() const noexcept { return m_closePending; }
    [[nodiscard]] bool ownsSurface(wl_surface* surface) const noexcept;
    [[nodiscard]] std::optional<LayerPopupParentContext>
    popupContext(wl_surface* surface) const noexcept;

    [[nodiscard]] bool onPopupPointerEvent(const PointerEvent& event);
    [[nodiscard]] bool onPopupKeyboardEvent(const KeyboardEvent& event);
    [[nodiscard]] bool onPointerEvent(const PointerEvent& event);
    [[nodiscard]] bool onKeyboardEvent(const KeyboardEvent& event);

    [[nodiscard]] DetachedWindowHost* surface() const noexcept { return m_surface.get(); }
    [[nodiscard]] InputDispatcher& input() noexcept { return m_input; }
    [[nodiscard]] const InputDispatcher& input() const noexcept { return m_input; }
    [[nodiscard]] SelectDropdownPopup& selectDropdown() noexcept { return m_dropdown; }
    [[nodiscard]] const SelectDropdownPopup& selectDropdown() const noexcept { return m_dropdown; }
    [[nodiscard]] const DetachedWindowHost::ResizeEdges& resizeEdges() const noexcept {
      return m_resizeEdges;
    }
    [[nodiscard]] Flex* frameRoot() const noexcept { return m_frameRoot.get(); }
    [[nodiscard]] Node* standardHeader() const noexcept { return m_standardHeader; }
    [[nodiscard]] DetachedWindowFooter* standardFooter() const noexcept { return m_standardFooter; }

  private:
    static InputArea* firstEditor(Node& node);
    void configureInputCallbacks();
    void ensureFrameRoot();
    void releaseMountedContent();
    void destroyFrameRoot();
    void applyFrameVisuals();
    void saveWindowSize();
    [[nodiscard]] bool isPointInHeader(float sceneX, float sceneY) const;
    void dispatchPointer(const PointerEvent& event);
    void updateTooltips(const PointerEvent& event, float x, float y);

    WaylandConnection& m_wayland;
    RenderContext& m_render;
    TextInputService* m_textInput = nullptr;
    ToplevelSurface* m_parent = nullptr;
    AnimationManager m_ownedAnimations;
    AnimationManager& m_animations;
    DetachedWindowConfig m_config;

    SelectDropdownPopup m_dropdown;
    std::unique_ptr<DetachedWindowHost> m_surface;
    InputDispatcher m_input;
    std::unique_ptr<Flex> m_frameRoot;
    DialogCornerArtwork m_cornerArtwork;
    Node* m_standardHeader = nullptr;
    Label* m_standardTitleLabel = nullptr;
    Button* m_standardCloseButton = nullptr;
    DetachedWindowFooter* m_standardFooter = nullptr;
    Node* m_mountedContent = nullptr;
    Node* m_mountedFooter = nullptr;
    Node* m_root = nullptr;
    Node* m_resizeRoot = nullptr;
    DetachedWindowHost::ResizeEdges m_resizeEdges{};
    std::vector<Node*> m_headerNodes;

    std::shared_ptr<int> m_alive = std::make_shared<int>(0);
    bool m_focusPending = false;
    bool m_pointerInside = false;
    bool m_closePending = false;
    bool m_tooltipOwned = false;

    std::chrono::steady_clock::time_point m_lastHeaderPress;
    float m_lastHeaderX = 0.0F;
    float m_lastHeaderY = 0.0F;
    bool m_hasHeaderPress = false;
  };

} // namespace ui
