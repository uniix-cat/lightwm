#include "compositor/Server.hpp"
#include "core/ToolkitTheme.hpp"

#include <QProcessEnvironment>
#include <QStandardPaths>
#include <algorithm>
#include <csignal>
#include <cstdlib>
#include <cstring>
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
    if (m_sigintSource) {
        wl_event_source_remove(m_sigintSource);
        m_sigintSource = nullptr;
    }
    if (m_sigtermSource) {
        wl_event_source_remove(m_sigtermSource);
        m_sigtermSource = nullptr;
    }
    m_toplevels.clear();

    if (m_display) {
        wl_display_destroy_clients(m_display);
        m_input.shutdown();
        m_outputs.shutdown();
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

    struct sigaction sa{};
    sa.sa_handler = SIG_IGN;
    sa.sa_flags = SA_NOCLDWAIT;
    ::sigaction(SIGCHLD, &sa, nullptr);

    m_startupCmd = startupCmd;
    m_config = ConfigStore::load();
    m_palette = paletteForName(m_config.themeName);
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

    wlr_compositor_create(m_display, 6, m_renderer);
    wlr_subcompositor_create(m_display);
    wlr_data_device_manager_create(m_display);
    wlr_primary_selection_v1_device_manager_create(m_display);
    wlr_viewporter_create(m_display);
    wlr_fractional_scale_manager_v1_create(m_display, 1);

    m_scene = wlr_scene_create();
    if (!m_scene) return false;
    m_backdropLayer = wlr_scene_tree_create(&m_scene->tree);
    m_windowLayer = wlr_scene_tree_create(&m_scene->tree);

    if (!m_outputs.init(m_display, m_backend, m_allocator, m_renderer, m_scene, m_backdropLayer, m_palette)) {
        return false;
    }
    if (!m_input.init(this, m_display, m_backend, m_outputs.layout(), m_config)) {
        return false;
    }

    m_xdgShell = wlr_xdg_shell_create(m_display, 5);
    if (!m_xdgShell) return false;
    m_newToplevelListener.attach(&m_xdgShell->events.new_toplevel, [this](void* data) {
        onNewToplevel(static_cast<wlr_xdg_toplevel*>(data));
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

    const char* socket = wl_display_add_socket_auto(m_display);
    if (!socket) return false;
    m_socketName = socket;
    ::setenv("WAYLAND_DISPLAY", m_socketName.c_str(), 1);

    auto onSignal = [](int, void* data) -> int {
        static_cast<Server*>(data)->quit();
        return 0;
    };
    wl_event_loop* loop = wl_display_get_event_loop(m_display);
    m_sigintSource = wl_event_loop_add_signal(loop, SIGINT, onSignal, this);
    m_sigtermSource = wl_event_loop_add_signal(loop, SIGTERM, onSignal, this);
    return true;
}

int Server::run() {
    if (!wlr_backend_start(m_backend)) {
        wlr_log(WLR_ERROR, "Failed to start wlroots backend");
        return 1;
    }
    wlr_log(WLR_INFO, "lightwm-compositor running on WAYLAND_DISPLAY=%s", m_socketName.c_str());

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
    const pid_t pid = ::fork();
    if (pid == 0) {
        ::setsid();
        ::setenv("WAYLAND_DISPLAY", m_socketName.c_str(), 1);
        ::execl("/bin/sh", "/bin/sh", "-c", cmd.c_str(), nullptr);
        ::_exit(127);
    }
}

void Server::spawnTerminal() {
    spawnCommand(resolveTerminal(m_config.terminal));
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
            }
        });
    }
    dv->requestModeListener.attach(&dec->events.request_mode, [applyMode](void*) {
        applyMode();
    });
    dv->destroyListener.attach(&dec->events.destroy, [dv](void*) {
        dv->commitListener.detach();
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
    pv->commitListener.attach(&popup->base->surface->events.commit, [pv](void*) {
        if (pv->xdgPopup->base->initial_commit) {
            wlr_xdg_surface_schedule_configure(pv->xdgPopup->base);
        }
    });
    pv->destroyListener.attach(&popup->events.destroy, [pv](void*) {
        pv->commitListener.detach();
        pv->destroyListener.detach();
        delete pv;
    });
}

void Server::onNewToplevel(wlr_xdg_toplevel* toplevel) {
    auto view = std::make_unique<ToplevelView>();
    view->server = this;
    view->xdgToplevel = toplevel;
    view->sceneTree = wlr_scene_xdg_surface_create(m_windowLayer, toplevel->base);
    view->sceneTree->node.data = view.get();
    toplevel->base->data = view->sceneTree;

    ToplevelView* raw = view.get();

    view->commitListener.attach(&toplevel->base->surface->events.commit, [this, raw](void*) {
        if (raw->xdgToplevel->base->initial_commit) {
            wlr_box outBox{};
            if (m_outputs.primaryOutputBox(outBox)) {
                const int gap = std::max(16, m_config.gapsOuter * 2);
                const int w = std::max(320, outBox.width - gap * 2);
                const int h = std::max(240, outBox.height - gap * 2);
                wlr_xdg_toplevel_set_size(raw->xdgToplevel, w, h);
                raw->x = outBox.x + gap;
                raw->y = outBox.y + gap;
                wlr_scene_node_set_position(&raw->sceneTree->node, raw->x, raw->y);
            } else {
                wlr_xdg_toplevel_set_size(raw->xdgToplevel, 0, 0);
            }
        }
    });

    view->mapListener.attach(&toplevel->base->surface->events.map, [this, raw](void*) {
        raw->mapped = true;
        focusToplevel(raw);
    });

    view->unmapListener.attach(&toplevel->base->surface->events.unmap, [this, raw](void*) {
        raw->mapped = false;
        if (m_opView == raw) {
            endInteractiveOp();
        }
        if (m_focused == raw) {
            m_focused = nullptr;
            for (auto it = m_toplevels.rbegin(); it != m_toplevels.rend(); ++it) {
                if ((*it).get() != raw && (*it)->mapped) {
                    focusToplevel((*it).get());
                    break;
                }
            }
            if (!m_focused) {
                wlr_seat_keyboard_notify_clear_focus(m_input.seat());
            }
        }
    });

    view->requestMoveListener.attach(&toplevel->events.request_move, [this, raw](void*) {
        beginInteractiveMove(raw);
    });

    view->requestResizeListener.attach(&toplevel->events.request_resize, [this, raw](void* data) {
        auto* ev = static_cast<wlr_xdg_toplevel_resize_event*>(data);
        beginInteractiveResize(raw, ev->edges);
    });

    view->requestMaximizeListener.attach(&toplevel->events.request_maximize, [raw](void*) {
        if (raw->xdgToplevel->base->initialized) {
            wlr_xdg_surface_schedule_configure(raw->xdgToplevel->base);
        }
    });

    view->requestFullscreenListener.attach(&toplevel->events.request_fullscreen, [this, raw](void*) {
        if (!raw->xdgToplevel->base->initialized) return;
        const bool fs = raw->xdgToplevel->requested.fullscreen;
        wlr_xdg_toplevel_set_fullscreen(raw->xdgToplevel, fs);
        if (fs) {
            wlr_box box{};
            if (m_outputs.outputBoxAt(raw->x, raw->y, box)) {
                raw->x = box.x;
                raw->y = box.y;
                wlr_scene_node_set_position(&raw->sceneTree->node, raw->x, raw->y);
                wlr_xdg_toplevel_set_size(raw->xdgToplevel, box.width, box.height);
            }
        }
    });

    view->destroyListener.attach(&toplevel->events.destroy, [this, raw](void*) {
        raw->mapListener.detach();
        raw->unmapListener.detach();
        raw->commitListener.detach();
        raw->destroyListener.detach();
        raw->requestMoveListener.detach();
        raw->requestResizeListener.detach();
        raw->requestMaximizeListener.detach();
        raw->requestFullscreenListener.detach();
        if (m_opView == raw) {
            endInteractiveOp();
        }
        if (m_focused == raw) {
            m_focused = nullptr;
        }
        m_toplevels.erase(
            std::remove_if(m_toplevels.begin(), m_toplevels.end(),
                           [raw](const auto& ptr) { return ptr.get() == raw; }),
            m_toplevels.end());
        if (!m_focused) {
            for (auto it = m_toplevels.rbegin(); it != m_toplevels.rend(); ++it) {
                if ((*it)->mapped) {
                    focusToplevel((*it).get());
                    break;
                }
            }
        }
    });

    m_toplevels.push_back(std::move(view));
}

ToplevelView* Server::toplevelAt(double lx, double ly, wlr_surface** outSurface, double* outSx, double* outSy) {
    wlr_scene_node* node = wlr_scene_node_at(&m_windowLayer->node, lx, ly, outSx, outSy);
    if (!node || node->type != WLR_SCENE_NODE_BUFFER) {
        if (outSurface) *outSurface = nullptr;
        return nullptr;
    }

    wlr_scene_buffer* sceneBuf = wlr_scene_buffer_from_node(node);
    wlr_scene_surface* sceneSurf = wlr_scene_surface_try_from_buffer(sceneBuf);
    if (outSurface) {
        *outSurface = sceneSurf ? sceneSurf->surface : nullptr;
    }

    wlr_scene_tree* tree = node->parent;
    while (tree && !tree->node.data) {
        tree = tree->node.parent;
    }
    return tree ? static_cast<ToplevelView*>(tree->node.data) : nullptr;
}

void Server::focusToplevel(ToplevelView* view) {
    if (!view || !view->mapped) return;
    if (m_focused && m_focused != view && m_focused->xdgToplevel && m_focused->xdgToplevel->base->initialized) {
        wlr_xdg_toplevel_set_activated(m_focused->xdgToplevel, false);
    }

    m_focused = view;
    wlr_scene_node_raise_to_top(&view->sceneTree->node);
    if (view->xdgToplevel->base->initialized) {
        wlr_xdg_toplevel_set_activated(view->xdgToplevel, true);
    }

    wlr_seat* seat = m_input.seat();
    if (wlr_keyboard* kb = wlr_seat_get_keyboard(seat)) {
        wlr_seat_keyboard_notify_enter(
            seat, view->xdgToplevel->base->surface, kb->keycodes, kb->num_keycodes, &kb->modifiers);
    }
}

void Server::closeFocusedToplevel() {
    if (m_focused && m_focused->xdgToplevel) {
        wlr_xdg_toplevel_send_close(m_focused->xdgToplevel);
    }
}

void Server::cycleFocus() {
    if (m_toplevels.size() < 2) return;
    auto it = std::find_if(m_toplevels.begin(), m_toplevels.end(),
                           [this](const auto& ptr) { return ptr.get() == m_focused; });
    for (size_t step = 1; step <= m_toplevels.size(); ++step) {
        const size_t base = (it == m_toplevels.end()) ? 0 : static_cast<size_t>(it - m_toplevels.begin());
        const size_t idx = (base + step) % m_toplevels.size();
        if (m_toplevels[idx]->mapped) {
            focusToplevel(m_toplevels[idx].get());
            return;
        }
    }
}

void Server::beginInteractiveMove(ToplevelView* view) {
    if (!view || !view->mapped) return;
    m_interactiveOp = InteractiveOp::Move;
    m_opView = view;
    m_grabX = m_input.cursorX() - view->x;
    m_grabY = m_input.cursorY() - view->y;
}

void Server::beginInteractiveResize(ToplevelView* view, uint32_t edges) {
    if (!view || !view->mapped) return;
    m_interactiveOp = InteractiveOp::Resize;
    m_opView = view;
    m_grabX = m_input.cursorX();
    m_grabY = m_input.cursorY();
    m_grabGeo = view->xdgToplevel->base->geometry;
    m_grabGeo.x += view->x;
    m_grabGeo.y += view->y;
    m_resizeEdges = edges;
}

void Server::updateInteractiveOp(double cursorX, double cursorY) {
    if (!m_opView) return;
    if (m_interactiveOp == InteractiveOp::Move) {
        m_opView->x = static_cast<int>(cursorX - m_grabX);
        m_opView->y = static_cast<int>(cursorY - m_grabY);
        wlr_scene_node_set_position(&m_opView->sceneTree->node, m_opView->x, m_opView->y);
        return;
    }
    if (m_interactiveOp == InteractiveOp::Resize) {
        const int dx = static_cast<int>(cursorX - m_grabX);
        const int dy = static_cast<int>(cursorY - m_grabY);
        int newW = m_grabGeo.width;
        int newH = m_grabGeo.height;
        if (m_resizeEdges & WLR_EDGE_RIGHT) newW += dx;
        if (m_resizeEdges & WLR_EDGE_BOTTOM) newH += dy;
        newW = std::max(160, newW);
        newH = std::max(120, newH);
        wlr_xdg_toplevel_set_size(m_opView->xdgToplevel, newW, newH);
    }
}

void Server::endInteractiveOp() {
    m_interactiveOp = InteractiveOp::None;
    m_opView = nullptr;
}

} // namespace lightwm::comp
