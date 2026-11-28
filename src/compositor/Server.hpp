#pragma once

#include "compositor/InputController.hpp"
#include "compositor/IpcServer.hpp"
#include "compositor/LayerShell.hpp"
#include "compositor/OutputPipeline.hpp"
#include "compositor/SessionLock.hpp"
#include "compositor/ShaderRenderer.hpp"
#include "compositor/ShaderWatcher.hpp"
#include "compositor/WlrCompat.hpp"
#include "compositor/WorkspaceManager.hpp"
#include "compositor/XWaylandBridge.hpp"
#include "core/Config.hpp"
#include "core/Theme.hpp"

#include <QJsonObject>
#include <memory>
#include <string>
#include <unordered_map>

namespace lightwm::comp {

struct PopupView {
    wlr_xdg_popup* xdgPopup = nullptr;
    wlr_scene_tree* sceneTree = nullptr;
    WlrListener commitListener;
    WlrListener surfaceDestroyListener;
    WlrListener destroyListener;
};

struct DecorationView {
    wlr_xdg_toplevel_decoration_v1* dec = nullptr;
    WlrListener commitListener;
    WlrListener surfaceDestroyListener;
    WlrListener requestModeListener;
    WlrListener destroyListener;
};

// Compositor orchestrator owning Wayland display, wlroots backend/scene, protocols, XWayland, and IPC.
class Server {
public:
    Server() = default;
    ~Server();

    bool init(const std::string& startupCmd = {});
    int run();
    void quit();

    void spawnCommand(const std::string& cmd);
    void spawnTerminal();
    void reloadConfig();

    void emitShellEvent(const QString& eventName, int delta = 0);
    void broadcastIpcState();

    OutputPipeline& outputs() { return m_outputs; }
    LayerShellController& layers() { return m_layers; }
    WorkspaceManager& workspaces() { return m_workspaces; }
    InputController& input() { return m_input; }
    SessionLockController& sessionLock() { return m_sessionLock; }

private:
    void onNewToplevelDecoration(wlr_xdg_toplevel_decoration_v1* dec);
    void onNewPopup(wlr_xdg_popup* popup);
    void handleIpcCommand(const QJsonObject& cmd);
    void updateIpcFdWatch(int fd, bool added);

    wl_display* m_display = nullptr;
    wlr_backend* m_backend = nullptr;
    wlr_renderer* m_renderer = nullptr;
    wlr_allocator* m_allocator = nullptr;
    wlr_compositor* m_compositor = nullptr;
    wlr_scene* m_scene = nullptr;

    wlr_scene_tree* m_bgLayer = nullptr;
    wlr_scene_tree* m_bottomLayer = nullptr;
    wlr_scene_tree* m_windowLayer = nullptr;
    wlr_scene_tree* m_unmanagedLayer = nullptr;
    wlr_scene_tree* m_topLayer = nullptr;
    wlr_scene_tree* m_overlayLayer = nullptr;
    wlr_scene_tree* m_lockLayer = nullptr;

    wlr_xdg_shell* m_xdgShell = nullptr;
    wlr_xdg_decoration_manager_v1* m_xdgDecorationMgr = nullptr;
    wlr_screencopy_manager_v1* m_screencopyMgr = nullptr;

    ConfigData m_config;
    ThemePalette m_palette;
    OutputPipeline m_outputs;
    LayerShellController m_layers;
    WorkspaceManager m_workspaces;
    InputController m_input;
    SessionLockController m_sessionLock;
    XWaylandBridge m_xwayland;
    ShaderRenderer m_shaderRenderer;
    ShaderWatcher m_shaderWatcher;
    std::unique_ptr<IpcServer> m_ipc;
    std::unordered_map<int, wl_event_source*> m_ipcEventSources;

    WlrListener m_newToplevelListener;
    WlrListener m_newPopupListener;
    WlrListener m_newDecorationListener;
    wl_event_source* m_sigintSource = nullptr;
    wl_event_source* m_sigtermSource = nullptr;
    wl_event_source* m_shaderWatchSource = nullptr;

    std::string m_socketName;
    std::string m_startupCmd;
};

} // namespace lightwm::comp
