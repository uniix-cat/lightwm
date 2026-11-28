#pragma once

#include "compositor/InputController.hpp"
#include "compositor/OutputPipeline.hpp"
#include "compositor/WlrCompat.hpp"
#include "core/Config.hpp"
#include "core/Theme.hpp"

#include <memory>
#include <string>
#include <vector>

namespace lightwm::comp {

enum class InteractiveOp {
    None,
    Move,
    Resize,
};

struct ToplevelView {
    class Server* server = nullptr;
    wlr_xdg_toplevel* xdgToplevel = nullptr;
    wlr_scene_tree* sceneTree = nullptr;
    int x = 0;
    int y = 0;
    bool mapped = false;

    WlrListener mapListener;
    WlrListener unmapListener;
    WlrListener commitListener;
    WlrListener destroyListener;
    WlrListener requestMoveListener;
    WlrListener requestResizeListener;
    WlrListener requestMaximizeListener;
    WlrListener requestFullscreenListener;
};

struct PopupView {
    wlr_xdg_popup* xdgPopup = nullptr;
    wlr_scene_tree* sceneTree = nullptr;
    WlrListener commitListener;
    WlrListener destroyListener;
};

struct DecorationView {
    wlr_xdg_toplevel_decoration_v1* dec = nullptr;
    WlrListener commitListener;
    WlrListener requestModeListener;
    WlrListener destroyListener;
};

// Stage 1 wlroots 0.20 compositor server orchestrating display, scene, xdg_shell, output, and input.
class Server {
public:
    Server() = default;
    ~Server();

    bool init(const std::string& startupCmd = {});
    int run();
    void quit();

    void spawnCommand(const std::string& cmd);
    void spawnTerminal();

    ToplevelView* toplevelAt(double lx, double ly, wlr_surface** outSurface, double* outSx, double* outSy);
    void focusToplevel(ToplevelView* view);
    void closeFocusedToplevel();
    void cycleFocus();

    void beginInteractiveMove(ToplevelView* view);
    void beginInteractiveResize(ToplevelView* view, uint32_t edges);
    void updateInteractiveOp(double cursorX, double cursorY);
    void endInteractiveOp();
    bool hasInteractiveOp() const { return m_interactiveOp != InteractiveOp::None; }

private:
    void onNewToplevel(wlr_xdg_toplevel* toplevel);
    void onNewPopup(wlr_xdg_popup* popup);
    void onNewToplevelDecoration(wlr_xdg_toplevel_decoration_v1* dec);

    wl_display* m_display = nullptr;
    wlr_backend* m_backend = nullptr;
    wlr_renderer* m_renderer = nullptr;
    wlr_allocator* m_allocator = nullptr;
    wlr_scene* m_scene = nullptr;
    wlr_scene_tree* m_backdropLayer = nullptr;
    wlr_scene_tree* m_windowLayer = nullptr;
    wlr_xdg_shell* m_xdgShell = nullptr;
    wlr_xdg_decoration_manager_v1* m_xdgDecorationMgr = nullptr;

    ConfigData m_config;
    ThemePalette m_palette;
    OutputPipeline m_outputs;
    InputController m_input;

    WlrListener m_newToplevelListener;
    WlrListener m_newPopupListener;
    WlrListener m_newDecorationListener;
    wl_event_source* m_sigintSource = nullptr;
    wl_event_source* m_sigtermSource = nullptr;

    std::vector<std::unique_ptr<ToplevelView>> m_toplevels;
    ToplevelView* m_focused = nullptr;

    InteractiveOp m_interactiveOp = InteractiveOp::None;
    ToplevelView* m_opView = nullptr;
    double m_grabX = 0.0;
    double m_grabY = 0.0;
    wlr_box m_grabGeo{};
    uint32_t m_resizeEdges = 0;

    std::string m_socketName;
    std::string m_startupCmd;
};

} // namespace lightwm::comp
