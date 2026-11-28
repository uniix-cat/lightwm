#pragma once

#include "compositor/OutputPipeline.hpp"
#include "compositor/WlrCompat.hpp"
#include "core/Config.hpp"
#include "core/Theme.hpp"
#include "wm/LayoutEngine.hpp"

#include <QJsonObject>
#include <memory>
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
    wlr_scene_tree* rootTree = nullptr;
    wlr_scene_tree* surfaceTree = nullptr;
    wlr_scene_rect* borders[4]{}; // top, bottom, left, right

    wlr_output* output = nullptr;
    int workspace = 1;
    bool floating = false;
    bool fullscreen = false;
    bool mapped = false;

    wm::Rect tiledRect{0, 0, 800, 600};
    wm::Rect floatRect{120, 90, 900, 620};
    bool floatInitialized = false;

    WlrListener mapListener;
    WlrListener unmapListener;
    WlrListener commitListener;
    WlrListener surfaceDestroyListener;
    WlrListener destroyListener;
    WlrListener setTitleListener;
    WlrListener setAppIdListener;
    WlrListener requestMoveListener;
    WlrListener requestResizeListener;
    WlrListener requestMaximizeListener;
    WlrListener requestFullscreenListener;
};

// Manages windows, workspaces 1..9, Dwindle BSP tiling, floating/fullscreen, borders, and focus.
class WorkspaceManager {
public:
    using StateChangedFn = std::function<void()>;

    WorkspaceManager() = default;
    ~WorkspaceManager();

    void init(
        wlr_scene_tree* windowLayer,
        OutputPipeline* outputs,
        const ConfigData& config,
        const ThemePalette& palette,
        StateChangedFn onStateChanged);

    void shutdown();
    void applyConfig(const ConfigData& config, const ThemePalette& palette);
    void setSceneBordersEnabled(bool enabled);

    const std::vector<std::unique_ptr<ToplevelView>>& windows() const { return m_windows; }
    ToplevelView* focused() const { return m_focused; }
    wm::Rect viewRect(const ToplevelView* view, const CompositorOutput* out) const { return activeRectFor(view, out); }

    void addToplevel(wlr_xdg_toplevel* toplevel, wlr_seat* seat, double cursorX, double cursorY);
    ToplevelView* toplevelAt(double lx, double ly, wlr_surface** outSurface, double* outSx, double* outSy) const;

    void focusToplevel(ToplevelView* view, wlr_seat* seat, bool suppressSeatFocus = false);
    void focusOutputWorkspace(CompositorOutput* out, wlr_seat* seat);
    void ensureValidFocus(CompositorOutput* out, wlr_seat* seat, bool suppressSeatFocus = false);

    void relayoutOutput(CompositorOutput* out);
    void relayoutAll();

    void switchWorkspace(int ws, wlr_seat* seat, bool suppressSeatFocus);
    void moveFocusedToWorkspace(int ws, wlr_seat* seat, bool suppressSeatFocus);
    void toggleFloatFocused(wlr_seat* seat);
    void toggleFullscreenFocused();
    void closeFocused();
    void focusDirection(FocusDirection dir, wlr_seat* seat);
    void cycleFocus(wlr_seat* seat);

    void beginInteractiveMove(ToplevelView* view, double cursorX, double cursorY);
    void beginInteractiveResize(ToplevelView* view, uint32_t edges, double cursorX, double cursorY);
    void updateInteractiveOp(double cursorX, double cursorY);
    void endInteractiveOp();
    bool hasInteractiveOp() const { return m_interactiveOp != InteractiveOp::None; }

    QJsonObject buildIpcState(const QString& keyboardLayout) const;

private:
    wm::Rect activeRectFor(const ToplevelView* view, const CompositorOutput* out) const;
    void applyGeometryAndBorders(ToplevelView* view, const wm::Rect& rect);
    void updateBorderColors();

    wlr_scene_tree* m_windowLayer = nullptr;
    OutputPipeline* m_outputs = nullptr;
    ConfigData m_config;
    ThemePalette m_palette;
    StateChangedFn m_onStateChanged;

    uint64_t m_nextId = 1;
    bool m_sceneBordersEnabled = true;
    std::vector<std::unique_ptr<ToplevelView>> m_windows;
    ToplevelView* m_focused = nullptr;

    InteractiveOp m_interactiveOp = InteractiveOp::None;
    ToplevelView* m_opView = nullptr;
    double m_grabX = 0.0;
    double m_grabY = 0.0;
    wm::Rect m_grabRect{};
    uint32_t m_resizeEdges = 0;
};

} // namespace lightwm::comp
