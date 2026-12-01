#pragma once

#include "compositor/LayoutEngine.hpp"
#include "compositor/OutputPipeline.hpp"
#include "compositor/WlrCompat.hpp"
#include "core/Config.hpp"
#include "core/Theme.hpp"

#include <QJsonObject>
#include <QString>
#include <chrono>
#include <memory>
#include <unordered_map>
#include <vector>

namespace lightwm::comp {

enum class InteractiveOp {
    None,
    Move,
    Resize,
};

enum class FocusDirection {
    Left,
    Down,
    Up,
    Right,
};

struct ToplevelView {
    class WorkspaceManager* mgr = nullptr;
    uint64_t id = 0;
    wlr_xdg_toplevel* xdgToplevel = nullptr;
    wlr_xwayland_surface* xsurface = nullptr;
    wlr_scene_tree* rootTree = nullptr;
    wlr_scene_tree* surfaceTree = nullptr;
    wlr_scene_rect* borders[4]{}; // top, bottom, left, right

    wlr_output* output = nullptr;
    int workspace = 1;
    bool floating = false;
    bool fullscreen = false;
    bool mapped = false;

    Rect tiledRect{0, 0, 800, 600};
    Rect floatRect{120, 90, 900, 620};
    bool floatInitialized = false;

    // Open animation state + raw pixel snapshot invalidation flag
    bool openAnimActive = false;
    float openAnimProgress = 1.0f; // eased [0..1]
    std::chrono::steady_clock::time_point openAnimStart{};
    mutable bool snapshotDirty = true;

    // Tiled layout transition (move/resize when the BSP layout changes, e.g. a
    // neighbour window opens or closes). Animates the rendered rect from
    // geomAnimFrom to the new tiledRect instead of snapping to it.
    bool geomAnimActive = false;
    float geomAnimProgress = 1.0f; // eased [0..1]
    std::chrono::steady_clock::time_point geomAnimStart{};
    Rect geomAnimFrom{};

    WlrListener mapListener;
    WlrListener unmapListener;
    WlrListener commitListener;
    WlrListener surfaceDestroyListener;
    WlrListener destroyListener;
    WlrListener associateListener;
    WlrListener dissociateListener;
    WlrListener sceneDestroyListener;
    WlrListener setTitleListener;
    WlrListener setAppIdListener;
    WlrListener requestConfigureListener;
    WlrListener requestMoveListener;
    WlrListener requestResizeListener;
    WlrListener requestMaximizeListener;
    WlrListener requestFullscreenListener;
    WlrListener requestActivateListener;

    wlr_surface* surface() const;
    QString titleString() const;
    QString appIdString() const;
    wlr_box contentGeometry(const Rect& fallback) const;
};

struct ClosingWindowAnim {
    uint64_t viewId = 0;
    wlr_output* output = nullptr;
    int workspace = 1;
    Rect rect{};
    int contentW = 0;
    int contentH = 0;
    float baseOpacity = 1.0f;
    float radiusPx = 0.0f;
    bool focused = false;
    float progress = 0.0f; // eased [0..1]
    std::chrono::steady_clock::time_point animStart{};
    int durationMs = 260;
};

struct WorkspaceTransition {
    enum class Mode { None, InteractiveSwipe, Animating };
    Mode mode = Mode::None;
    int baseWorkspace = 1;
    int targetWorkspace = 1;
    int direction = 0; // +1 moving forward (next ws), -1 moving backward (prev ws)
    double startProgress = 0.0;
    double currentProgress = 0.0;
    bool committingTarget = false;
    std::chrono::steady_clock::time_point animStart{};
    int durationMs = 240;
};

// Manages Wayland & XWayland windows, workspaces 1..9, Dwindle BSP tiling,
// animated workspace switch/swipe transitions, borders, and focus.
class WorkspaceManager {
public:
    using StateChangedFn = std::function<void()>;
    using OutputFullscreenFn = std::function<void(wlr_output*, bool)>;

    WorkspaceManager() = default;
    ~WorkspaceManager();

    void init(
        wlr_scene_tree* windowLayer,
        OutputPipeline* outputs,
        const ConfigData& config,
        const ThemePalette& palette,
        StateChangedFn onStateChanged);

    void setOutputFullscreenCallback(OutputFullscreenFn cb) { m_onOutputFullscreen = std::move(cb); }
    void shutdown();
    void applyConfig(const ConfigData& config, const ThemePalette& palette);
    void setSceneBordersEnabled(bool enabled);

    const std::vector<std::unique_ptr<ToplevelView>>& windows() const { return m_windows; }
    ToplevelView* focused() const { return m_focused; }
    Rect viewRect(const ToplevelView* view, const CompositorOutput* out) const { return activeRectFor(view, out); }
    bool isGeometryAnimating(const ToplevelView* view) const { return view && view->geomAnimActive; }
    bool hasFullscreenOnOutput(const CompositorOutput* out) const;

    void addToplevel(wlr_xdg_toplevel* toplevel, wlr_seat* seat, double cursorX, double cursorY);
    void addXWaylandSurface(wlr_xwayland_surface* xsurface, wlr_seat* seat, double cursorX, double cursorY);
    ToplevelView* toplevelAt(double lx, double ly, wlr_surface** outSurface, double* outSx, double* outSy) const;

    void focusToplevel(ToplevelView* view, wlr_seat* seat, bool suppressSeatFocus = false);
    void ensureValidFocus(CompositorOutput* out, wlr_seat* seat, bool suppressSeatFocus = false);

    void relayoutOutput(CompositorOutput* out);
    void relayoutAll();

    void switchWorkspace(int ws, wlr_seat* seat, bool suppressSeatFocus);
    void moveFocusedToWorkspace(int ws, wlr_seat* seat, bool suppressSeatFocus);
    void toggleFloatFocused(wlr_seat* seat);
    void toggleFullscreenFocused();
    void closeFocused();
    void focusDirection(FocusDirection dir, wlr_seat* seat);
    void cycleFocus(wlr_seat* seat, bool reverse = false);

    // 3-finger touchpad swipe gesture + slide / window open-close animations
    void beginSwipeGesture(double cursorX, double cursorY);
    void updateSwipeGesture(double totalDx, double totalDy);
    void endSwipeGesture(bool cancelled, wlr_seat* seat, bool suppressSeatFocus);
    void stepAnimations(CompositorOutput* out);
    bool isWorkspaceVisible(const CompositorOutput* out, int ws) const;
    float workspaceShiftLogicalX(const CompositorOutput* out, int ws) const;
    bool hasActiveTransition(const CompositorOutput* out) const;
    const std::vector<ClosingWindowAnim>& closingWindows() const { return m_closingAnims; }
    std::vector<uint64_t> takeExpiredSnapshotIds();
    static double evaluateAnimCurve(const QString& curveSpec, double t);

    void beginInteractiveMove(ToplevelView* view, double cursorX, double cursorY);
    void beginInteractiveResize(ToplevelView* view, uint32_t edges, double cursorX, double cursorY);
    void updateInteractiveOp(double cursorX, double cursorY);
    void endInteractiveOp();
    bool hasInteractiveOp() const { return m_interactiveOp != InteractiveOp::None; }

    QJsonObject buildIpcState(const QString& keyboardLayout) const;

private:
    Rect activeRectFor(const ToplevelView* view, const CompositorOutput* out) const;
    Rect targetRectFor(const ToplevelView* view, const CompositorOutput* out) const;
    void applyGeometryAndBorders(ToplevelView* view, const Rect& rect);
    void updateBorderColors();
    void removeView(ToplevelView* raw, wlr_seat* seat);
    void startOpenAnimation(ToplevelView* view);
    void queueClosingAnimation(ToplevelView* view);
    static double easeOutCubic(double t);

    wlr_scene_tree* m_windowLayer = nullptr;
    OutputPipeline* m_outputs = nullptr;
    ConfigData m_config;
    ThemePalette m_palette;
    StateChangedFn m_onStateChanged;
    OutputFullscreenFn m_onOutputFullscreen;

    uint64_t m_nextId = 1;
    bool m_sceneBordersEnabled = true;
    std::vector<std::unique_ptr<ToplevelView>> m_windows;
    std::vector<ClosingWindowAnim> m_closingAnims;
    std::vector<uint64_t> m_expiredSnapshotIds;
    ToplevelView* m_focused = nullptr;

    std::unordered_map<wlr_output*, WorkspaceTransition> m_transitions;
    wlr_output* m_swipeOutput = nullptr;

    InteractiveOp m_interactiveOp = InteractiveOp::None;
    ToplevelView* m_opView = nullptr;
    double m_grabX = 0.0;
    double m_grabY = 0.0;
    Rect m_grabRect{};
    uint32_t m_resizeEdges = 0;
};

} // namespace lightwm::comp
