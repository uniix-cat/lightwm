#include "compositor/Server.hpp"
#include "core/IpcProtocol.hpp"
#include "core/ToolkitTheme.hpp"

#include <QStandardPaths>
#include <csignal>
#include <cstdlib>
#include <sys/wait.h>
#include <unistd.h>

namespace lightwm::comp {

namespace {

std::string resolveTerminal(const QString& configured) {
    if (!configured.isEmpty() && !QStandardPaths::findExecutable(configured).isEmpty()) {
        return configured.toStdString();
    }
    for (const char* cand : {"kitty", "foot", "alacritty", "wezterm", "ghostty", "konsole", "xterm"}) {
        if (!QStandardPaths::findExecutable(QString::fromLatin1(cand)).isEmpty()) {
            return cand;
        }
    }
    return configured.toStdString();
}

} // namespace

Server::~Server() {
    m_newToplevelListener.detach();
    m_newPopupListener.detach();
    m_newDecorationListener.detach();

    if (m_ipc) {
        m_ipc->stop();
        m_ipc.reset();
    }
    for (auto& [fd, src] : m_ipcEventSources) {
        (void)fd;
        if (src) wl_event_source_remove(src);
    }
    m_ipcEventSources.clear();

    if (m_sigintSource) {
        wl_event_source_remove(m_sigintSource);
        m_sigintSource = nullptr;
    }
    if (m_sigtermSource) {
        wl_event_source_remove(m_sigtermSource);
        m_sigtermSource = nullptr;
    }
    if (m_shaderWatchSource) {
        wl_event_source_remove(m_shaderWatchSource);
        m_shaderWatchSource = nullptr;
    }
    m_shaderWatcher.shutdown();

    if (m_display) {
        m_xwayland.shutdown();
        m_sessionLock.shutdown();
        wl_display_destroy_clients(m_display);
        m_workspaces.shutdown();
        m_layers.shutdown();
        m_input.shutdown();
        m_outputs.shutdown();
        m_shaderRenderer.shutdown();
        if (m_scene) {
            wlr_scene_node_destroy(&m_scene->tree.node);
            m_scene = nullptr;
        }
        wlr_allocator_destroy(m_allocator);
        m_allocator = nullptr;
        wlr_renderer_destroy(m_renderer);
        m_renderer = nullptr;
        wlr_backend_destroy(m_backend);
        m_backend = nullptr;
        wl_display_destroy(m_display);
        m_display = nullptr;
    }
}

bool Server::init(const std::string& startupCmd) {
    wlr_log_init(WLR_INFO, nullptr);

    m_startupCmd = startupCmd;
    m_config = ConfigStore::load();
    m_palette = paletteForConfig(m_config);
    ToolkitTheme::applyToProcessEnvironment(m_config);

    m_display = wl_display_create();
    if (!m_display) return false;

    m_backend = wlr_backend_autocreate(wl_display_get_event_loop(m_display), nullptr);
    if (!m_backend) return false;

    m_renderer = wlr_renderer_autocreate(m_backend);
    if (!m_renderer) return false;
    wlr_renderer_init_wl_shm(m_renderer, m_display);
    if (wlr_renderer_get_texture_formats(m_renderer, WLR_BUFFER_CAP_DMABUF)) {
        wlr_linux_dmabuf_v1_create_with_renderer(m_display, 4, m_renderer);
    }

    m_allocator = wlr_allocator_autocreate(m_backend, m_renderer);
    if (!m_allocator) return false;

    m_compositor = wlr_compositor_create(m_display, 6, m_renderer);
    if (!m_compositor) return false;
    wlr_subcompositor_create(m_display);
    wlr_data_device_manager_create(m_display);
    wlr_primary_selection_v1_device_manager_create(m_display);
    wlr_viewporter_create(m_display);
    wlr_fractional_scale_manager_v1_create(m_display, 1);
    m_screencopyMgr = wlr_screencopy_manager_v1_create(m_display);

    m_scene = wlr_scene_create();
    if (!m_scene) return false;
    m_bgLayer = wlr_scene_tree_create(&m_scene->tree);
    m_bottomLayer = wlr_scene_tree_create(&m_scene->tree);
    m_windowLayer = wlr_scene_tree_create(&m_scene->tree);
    m_unmanagedLayer = wlr_scene_tree_create(&m_scene->tree);
    m_topLayer = wlr_scene_tree_create(&m_scene->tree);
    m_overlayLayer = wlr_scene_tree_create(&m_scene->tree);
    m_lockLayer = wlr_scene_tree_create(&m_scene->tree);
    wlr_scene_node_set_enabled(&m_lockLayer->node, false);

    const bool customRendererReady = m_shaderRenderer.init(m_renderer, m_config.customShaderName);

    const bool okOut = m_outputs.init(
        m_display, m_backend, m_allocator, m_renderer, m_scene, m_bgLayer,
        m_palette, m_config.outputScales,
        [this](CompositorOutput* out) {
            m_workspaces.relayoutOutput(out);
            m_sessionLock.reconfigureOutputs();
        },
        [this]() { broadcastIpcState(); },
        [this](CompositorOutput* out) -> bool {
            m_workspaces.stepAnimations(out);
            const bool ok = m_shaderRenderer.renderOutput(
                out, m_bgLayer, m_bottomLayer, m_windowLayer, m_unmanagedLayer,
                m_topLayer, m_overlayLayer, m_lockLayer, m_sessionLock.isLocked(),
                m_workspaces, m_config, m_palette);
            if (ok && m_workspaces.hasActiveTransition(out)) {
                m_outputs.scheduleFrame(out->wl);
            }
            return ok;
        },
        [this](wlr_output* wlOut) {
            m_shaderRenderer.releaseOutput(wlOut);
            m_layers.setOutputFullscreen(wlOut, false);
        });
    if (!okOut) return false;
    m_outputs.setPreferIntegerScaling(m_config.preferIntegerScaling);

    m_workspaces.init(m_windowLayer, &m_outputs, m_config, m_palette, [this]() { broadcastIpcState(); });
    m_workspaces.setSceneBordersEnabled(!customRendererReady);
    m_workspaces.setOutputFullscreenCallback([this](wlr_output* wlOut, bool fullscreen) {
        if (m_layers.setOutputFullscreen(wlOut, fullscreen)) {
            m_input.refreshPointerFocus();
        }
    });

    const bool okLayer = m_layers.init(
        m_display, m_bgLayer, m_bottomLayer, m_topLayer, m_overlayLayer,
        [this](wlr_output* pref) -> wlr_output* {
            if (pref) return pref;
            CompositorOutput* p = m_outputs.primaryOutput();
            return p ? p->wl : nullptr;
        },
        [this](wlr_output* out) { return m_outputs.fullBox(out); },
        [this](wlr_output* out, const wlr_box& usable) { m_outputs.setUsableBox(out, usable); },
        [this](wlr_surface* exclusive) { m_input.setExclusiveLayerSurface(exclusive); },
        [this](wlr_output* out) { m_outputs.scheduleFrame(out); });
    if (!okLayer) return false;

    if (!m_input.init(this, m_display, m_backend, m_outputs.layout(), m_config)) {
        return false;
    }

    if (!m_sessionLock.init(
            m_display, m_lockLayer,
            [this](wlr_output* out) { return m_outputs.fullBox(out); },
            [this](wlr_surface* surf) { m_input.focusSurface(surf); },
            [this](bool locked) {
                if (locked) {
                    wlr_seat_keyboard_notify_clear_focus(m_input.seat());
                } else {
                    if (CompositorOutput* p = m_outputs.primaryOutput()) {
                        m_workspaces.ensureValidFocus(p, m_input.seat(), false);
                    }
                }
                m_outputs.scheduleFrame();
            },
            [this](wlr_output* out) { m_outputs.scheduleFrame(out); })) {
        return false;
    }

    m_xdgShell = wlr_xdg_shell_create(m_display, 5);
    if (!m_xdgShell) return false;
    m_newToplevelListener.attach(&m_xdgShell->events.new_toplevel, [this](void* data) {
        m_workspaces.addToplevel(
            static_cast<wlr_xdg_toplevel*>(data),
            m_input.seat(), m_input.cursorX(), m_input.cursorY());
    });
    m_newPopupListener.attach(&m_xdgShell->events.new_popup, [this](void* data) {
        onNewPopup(static_cast<wlr_xdg_popup*>(data));
    });

    m_xdgDecorationMgr = wlr_xdg_decoration_manager_v1_create(m_display);
    if (m_xdgDecorationMgr) {
        m_newDecorationListener.attach(&m_xdgDecorationMgr->events.new_toplevel_decoration, [this](void* data) {
            onNewToplevelDecoration(static_cast<wlr_xdg_toplevel_decoration_v1*>(data));
        });
    }

    m_xwayland.init(
        m_display, m_compositor, m_input.seat(), m_unmanagedLayer,
        [this](wlr_xwayland_surface* xs) {
            m_workspaces.addXWaylandSurface(xs, m_input.seat(), m_input.cursorX(), m_input.cursorY());
        },
        [this](wlr_surface* surf) { m_input.focusSurface(surf); },
        [this]() { m_outputs.scheduleFrame(); });

    const char* socket = wl_display_add_socket_auto(m_display);
    if (!socket) return false;
    m_socketName = socket;
    ::setenv("WAYLAND_DISPLAY", m_socketName.c_str(), 1);

    m_ipc = std::make_unique<IpcServer>([this](const QJsonObject& cmd) {
        handleIpcCommand(cmd);
    });
    m_ipc->setFdWatchCallback([this](int fd, bool added) {
        updateIpcFdWatch(fd, added);
    });
    const QString ipcPath = ipc::socketPath();
    if (!m_ipc->start(ipcPath.toStdString())) {
        wlr_log(WLR_ERROR, "Failed to bind IPC socket at %s", ipcPath.toUtf8().constData());
        return false;
    }

    auto onSignal = [](int, void* data) -> int {
        static_cast<Server*>(data)->quit();
        return 0;
    };
    wl_event_loop* loop = wl_display_get_event_loop(m_display);
    m_sigintSource = wl_event_loop_add_signal(loop, SIGINT, onSignal, this);
    m_sigtermSource = wl_event_loop_add_signal(loop, SIGTERM, onSignal, this);

    m_shaderWatcher.init([this]() {
        if (m_shaderRenderer.reloadShaders(m_config.customShaderName)) {
            m_outputs.scheduleFrame();
        }
    });
    if (m_shaderWatcher.watchFd() >= 0) {
        m_shaderWatchSource = wl_event_loop_add_fd(
            loop, m_shaderWatcher.watchFd(), WL_EVENT_READABLE,
            [](int, uint32_t, void* data) -> int {
                static_cast<Server*>(data)->m_shaderWatcher.handleReadable();
                return 0;
            },
            this);
    }

    broadcastIpcState();
    return true;
}

int Server::run() {
    if (!wlr_backend_start(m_backend)) {
        wlr_log(WLR_ERROR, "Failed to start wlroots backend");
        return 1;
    }
    wlr_log(WLR_INFO, "lightwm-compositor running on WAYLAND_DISPLAY=%s (DISPLAY=%s)",
            m_socketName.c_str(),
            m_xwayland.displayName().empty() ? "none" : m_xwayland.displayName().c_str());

    if (!m_startupCmd.empty()) {
        spawnCommand(m_startupCmd);
    }

    wl_display_run(m_display);
    return 0;
}

void Server::quit() {
    if (m_display) {
        wl_display_terminate(m_display);
    }
}

void Server::spawnCommand(const std::string& cmd) {
    if (cmd.empty()) return;
    // Double-fork so detached children are reparented to init without setting SIGCHLD=SIG_IGN,
    // which would break waitpid() inside Xwayland (e.g. xkbcomp) across execve().
    const pid_t pid = ::fork();
    if (pid == 0) {
        ::setsid();
        const pid_t inner = ::fork();
        if (inner == 0) {
            ::setenv("WAYLAND_DISPLAY", m_socketName.c_str(), 1);
            const std::string xdisp = m_xwayland.displayName();
            if (!xdisp.empty()) {
                ::setenv("DISPLAY", xdisp.c_str(), 1);
            }
            ::execl("/bin/sh", "/bin/sh", "-c", cmd.c_str(), nullptr);
            ::_exit(127);
        }
        ::_exit(0);
    }
    if (pid > 0) {
        ::waitpid(pid, nullptr, 0);
    }
}

void Server::spawnTerminal() {
    spawnCommand(resolveTerminal(m_config.terminal));
}

void Server::reloadConfig() {
    const QString prevShader = m_config.customShaderName;
    m_config = ConfigStore::load();
    m_palette = paletteForConfig(m_config);
    ToolkitTheme::applyToProcessEnvironment(m_config);
    if (m_config.customShaderName != prevShader) {
        m_shaderRenderer.reloadShaders(m_config.customShaderName);
    }
    m_outputs.setPalette(m_palette);
    m_outputs.setPreferIntegerScaling(m_config.preferIntegerScaling);
    m_outputs.applyDesiredScales(m_config.outputScales);
    m_workspaces.applyConfig(m_config, m_palette);
    m_input.applyConfig(m_config);
    m_outputs.scheduleFrame();
    broadcastIpcState();
}

void Server::emitShellEvent(const QString& eventName, int delta) {
    if (!m_ipc) return;
    QJsonObject ev;
    ev.insert(QStringLiteral("event"), eventName);
    if (delta != 0) ev.insert(QStringLiteral("delta"), delta);
    m_ipc->broadcastState(ev);
}

void Server::broadcastIpcState() {
    if (!m_ipc) return;
    m_ipc->broadcastState(m_workspaces.buildIpcState(m_input.keyboardLayout()));
}

void Server::handleIpcCommand(const QJsonObject& cmd) {
    if (m_sessionLock.isLocked()) return;
    const QString action = cmd.value(QStringLiteral("cmd")).toString();
    if (action == QStringLiteral("switch_workspace")) {
        m_workspaces.switchWorkspace(
            cmd.value(QStringLiteral("workspace")).toInt(1),
            m_input.seat(), m_input.hasExclusiveFocus());
    } else if (action == QStringLiteral("swipe_workspace")) {
        const int delta = cmd.value(QStringLiteral("delta")).toInt(1);
        CompositorOutput* p = m_outputs.primaryOutput();
        if (p) {
            m_workspaces.switchWorkspace(p->activeWorkspace + delta, m_input.seat(), m_input.hasExclusiveFocus());
        }
    } else if (action == QStringLiteral("toggle_float")) {
        m_workspaces.toggleFloatFocused(m_input.seat());
    } else if (action == QStringLiteral("close_focused")) {
        m_workspaces.closeFocused();
    } else if (action == QStringLiteral("reload_config")) {
        reloadConfig();
    } else if (action == QStringLiteral("spawn_terminal")) {
        spawnTerminal();
    } else if (cmd.contains(QStringLiteral("event")) && m_ipc) {
        m_ipc->broadcastState(cmd);
    }
}

void Server::updateIpcFdWatch(int fd, bool added) {
    if (!m_display || fd < 0) return;
    if (!added) {
        auto it = m_ipcEventSources.find(fd);
        if (it != m_ipcEventSources.end()) {
            if (it->second) wl_event_source_remove(it->second);
            m_ipcEventSources.erase(it);
        }
        return;
    }

    wl_event_loop* loop = wl_display_get_event_loop(m_display);
    wl_event_source* src = wl_event_loop_add_fd(
        loop, fd, WL_EVENT_READABLE,
        [](int readyFd, uint32_t, void* data) -> int {
            auto* self = static_cast<Server*>(data);
            if (self && self->m_ipc) {
                self->m_ipc->handleFdReadable(readyFd);
            }
            return 0;
        },
        this);
    if (src) {
        m_ipcEventSources[fd] = src;
    }
}

void Server::onNewToplevelDecoration(wlr_xdg_toplevel_decoration_v1* dec) {
    if (!dec || !dec->toplevel || !dec->toplevel->base) return;
    auto* dv = new DecorationView{
        .dec = dec,
    };
    auto applyMode = [dec]() {
        if (dec->toplevel && dec->toplevel->base && dec->toplevel->base->initialized) {
            wlr_xdg_toplevel_decoration_v1_set_mode(dec, WLR_XDG_TOPLEVEL_DECORATION_V1_MODE_SERVER_SIDE);
        }
    };
    if (dec->toplevel->base->initialized) {
        applyMode();
    } else if (dec->toplevel->base->surface) {
        dv->commitListener.attach(&dec->toplevel->base->surface->events.commit, [dv, applyMode](void*) {
            if (dv->dec->toplevel->base->initialized) {
                applyMode();
                dv->commitListener.detach();
                dv->surfaceDestroyListener.detach();
            }
        });
        dv->surfaceDestroyListener.attach(&dec->toplevel->base->surface->events.destroy, [dv](void*) {
            dv->commitListener.detach();
            dv->surfaceDestroyListener.detach();
        });
    }
    dv->requestModeListener.attach(&dec->events.request_mode, [applyMode](void*) {
        applyMode();
    });
    dv->destroyListener.attach(&dec->events.destroy, [dv](void*) {
        dv->commitListener.detach();
        dv->surfaceDestroyListener.detach();
        dv->requestModeListener.detach();
        dv->destroyListener.detach();
        delete dv;
    });
}

void Server::onNewPopup(wlr_xdg_popup* popup) {
    if (!popup || !popup->base) return;
    wlr_xdg_surface* parentXdg = popup->parent ? wlr_xdg_surface_try_from_wlr_surface(popup->parent) : nullptr;
    wlr_scene_tree* parentTree = (parentXdg && parentXdg->data)
                                     ? static_cast<wlr_scene_tree*>(parentXdg->data)
                                     : m_windowLayer;
    wlr_scene_tree* popupTree = wlr_scene_xdg_surface_create(parentTree, popup->base);
    popup->base->data = popupTree;

    auto* pv = new PopupView{
        .xdgPopup = popup,
        .sceneTree = popupTree,
    };
    pv->commitListener.attach(&popup->base->surface->events.commit, [this, pv](void*) {
        if (pv->xdgPopup->base->initial_commit) {
            wlr_xdg_surface_schedule_configure(pv->xdgPopup->base);
        }
        m_outputs.scheduleFrame();
    });
    pv->surfaceDestroyListener.attach(&popup->base->surface->events.destroy, [pv](void*) {
        pv->commitListener.detach();
        pv->surfaceDestroyListener.detach();
    });
    pv->destroyListener.attach(&popup->events.destroy, [pv](void*) {
        pv->commitListener.detach();
        pv->surfaceDestroyListener.detach();
        pv->destroyListener.detach();
        delete pv;
    });
}

} // namespace lightwm::comp
