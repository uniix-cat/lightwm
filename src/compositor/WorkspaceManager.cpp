#include "compositor/WorkspaceManager.hpp"

#include <QJsonArray>
#include <algorithm>
#include <cmath>
#include <tuple>

namespace lightwm::comp {

namespace {

wm::Rect boxToRect(const wlr_box& b) {
    return wm::Rect{b.x, b.y, b.width, b.height};
}

} // namespace

WorkspaceManager::~WorkspaceManager() {
    shutdown();
}

void WorkspaceManager::shutdown() {
    m_focused = nullptr;
    m_opView = nullptr;
    m_interactiveOp = InteractiveOp::None;
    m_windows.clear();
}

void WorkspaceManager::init(
    wlr_scene_tree* windowLayer,
    OutputPipeline* outputs,
    const ConfigData& config,
    const ThemePalette& palette,
    StateChangedFn onStateChanged) {
    m_windowLayer = windowLayer;
    m_outputs = outputs;
    m_config = config;
    m_palette = palette;
    m_onStateChanged = std::move(onStateChanged);
}

void WorkspaceManager::applyConfig(const ConfigData& config, const ThemePalette& palette) {
    m_config = config;
    m_palette = palette;
    for (auto& w : m_windows) {
        w->workspace = std::clamp(w->workspace, 1, m_config.workspaceCount);
    }
    for (auto& out : m_outputs->outputs()) {
        out->activeWorkspace = std::clamp(out->activeWorkspace, 1, m_config.workspaceCount);
    }
    relayoutAll();
    updateBorderColors();
    if (m_outputs) m_outputs->scheduleFrame();
    if (m_onStateChanged) m_onStateChanged();
}

void WorkspaceManager::setSceneBordersEnabled(bool enabled) {
    m_sceneBordersEnabled = enabled;
    for (auto& w : m_windows) {
        if (CompositorOutput* out = m_outputs ? m_outputs->findByWlr(w->output) : nullptr) {
            applyGeometryAndBorders(w.get(), activeRectFor(w.get(), out));
        }
    }
}

void WorkspaceManager::addToplevel(
    wlr_xdg_toplevel* toplevel,
    wlr_seat* seat,
    double cursorX,
    double cursorY) {
    if (!toplevel || !toplevel->base || !m_windowLayer) return;

    auto view = std::make_unique<ToplevelView>();
    view->mgr = this;
    view->id = m_nextId++;
    view->xdgToplevel = toplevel;
    view->rootTree = wlr_scene_tree_create(m_windowLayer);
    view->rootTree->node.data = view.get();

    const float initCol[4] = {0.25f, 0.28f, 0.30f, 1.0f};
    for (int i = 0; i < 4; ++i) {
        view->borders[i] = wlr_scene_rect_create(view->rootTree, 0, 0, initCol);
    }
    view->surfaceTree = wlr_scene_xdg_surface_create(view->rootTree, toplevel->base);
    toplevel->base->data = view->surfaceTree;

    CompositorOutput* targetOut = m_outputs->outputAt(cursorX, cursorY);
    if (!targetOut) targetOut = m_outputs->primaryOutput();
    view->output = targetOut ? targetOut->wl : nullptr;
    view->workspace = targetOut ? targetOut->activeWorkspace : 1;
    view->floating = (toplevel->parent != nullptr);

    ToplevelView* raw = view.get();

    view->commitListener.attach(&toplevel->base->surface->events.commit, [this, raw](void*) {
        if (!raw->xdgToplevel || !raw->xdgToplevel->base) return;
        if (raw->xdgToplevel->base->initial_commit) {
            CompositorOutput* out = m_outputs->findByWlr(raw->output);
            if (!out) out = m_outputs->primaryOutput();
            if (out) {
                raw->output = out->wl;
                relayoutOutput(out);
            } else {
                wlr_xdg_toplevel_set_size(raw->xdgToplevel, 0, 0);
            }
            return;
        }
        if (raw->mapped) {
            CompositorOutput* out = m_outputs->findByWlr(raw->output);
            if (out) {
                applyGeometryAndBorders(raw, activeRectFor(raw, out));
                m_outputs->scheduleFrame(out->wl);
            }
        }
    });

    view->mapListener.attach(&toplevel->base->surface->events.map, [this, raw, seat](void*) {
        raw->mapped = true;
        CompositorOutput* out = m_outputs->findByWlr(raw->output);
        if (!out) out = m_outputs->primaryOutput();
        if (out) {
            raw->output = out->wl;
            if (!raw->floatInitialized) {
                const wlr_box geo = raw->xdgToplevel->base->geometry;
                const int fw = geo.width > 64 ? geo.width : std::max(360, out->usableBox.width / 2);
                const int fh = geo.height > 64 ? geo.height : std::max(260, out->usableBox.height / 2);
                raw->floatRect = wm::Rect{
                    out->usableBox.x + (out->usableBox.width - fw) / 2,
                    out->usableBox.y + (out->usableBox.height - fh) / 2,
                    fw,
                    fh,
                };
                raw->floatInitialized = true;
            }
            relayoutOutput(out);
            if (raw->workspace == out->activeWorkspace) {
                focusToplevel(raw, seat);
            }
        }
        if (m_onStateChanged) m_onStateChanged();
    });

    view->unmapListener.attach(&toplevel->base->surface->events.unmap, [this, raw, seat](void*) {
        raw->mapped = false;
        if (m_opView == raw) endInteractiveOp();
        if (m_focused == raw) m_focused = nullptr;
        CompositorOutput* out = m_outputs->findByWlr(raw->output);
        if (out) {
            relayoutOutput(out);
            ensureValidFocus(out, seat);
        }
        if (m_onStateChanged) m_onStateChanged();
    });

    view->setTitleListener.attach(&toplevel->events.set_title, [this](void*) {
        if (m_onStateChanged) m_onStateChanged();
    });
    view->setAppIdListener.attach(&toplevel->events.set_app_id, [this](void*) {
        if (m_onStateChanged) m_onStateChanged();
    });

    view->requestMoveListener.attach(&toplevel->events.request_move, [this, raw](void*) {
        if (!raw->floating) {
            raw->floating = true;
            if (!raw->floatInitialized) {
                raw->floatRect = raw->tiledRect;
                raw->floatInitialized = true;
            }
            if (auto* out = m_outputs->findByWlr(raw->output)) relayoutOutput(out);
        }
        beginInteractiveMove(raw, raw->floatRect.x + raw->floatRect.width / 2.0,
                             raw->floatRect.y + 12.0);
    });

    view->requestResizeListener.attach(&toplevel->events.request_resize, [this, raw](void* data) {
        auto* ev = static_cast<wlr_xdg_toplevel_resize_event*>(data);
        if (!raw->floating) {
            raw->floating = true;
            if (!raw->floatInitialized) {
                raw->floatRect = raw->tiledRect;
                raw->floatInitialized = true;
            }
            if (auto* out = m_outputs->findByWlr(raw->output)) relayoutOutput(out);
        }
        beginInteractiveResize(raw, ev->edges, raw->floatRect.x + raw->floatRect.width,
                               raw->floatRect.y + raw->floatRect.height);
    });

    view->requestMaximizeListener.attach(&toplevel->events.request_maximize, [raw](void*) {
        if (raw->xdgToplevel->base->initialized) {
            wlr_xdg_surface_schedule_configure(raw->xdgToplevel->base);
        }
    });

    view->requestFullscreenListener.attach(&toplevel->events.request_fullscreen, [this, raw](void*) {
        if (!raw->xdgToplevel->base->initialized) return;
        raw->fullscreen = raw->xdgToplevel->requested.fullscreen;
        if (auto* out = m_outputs->findByWlr(raw->output)) relayoutOutput(out);
        if (m_onStateChanged) m_onStateChanged();
    });

    view->surfaceDestroyListener.attach(&toplevel->base->surface->events.destroy, [raw](void*) {
        raw->mapListener.detach();
        raw->unmapListener.detach();
        raw->commitListener.detach();
        raw->surfaceDestroyListener.detach();
    });

    view->destroyListener.attach(&toplevel->events.destroy, [this, raw, seat](void*) {
        raw->mapListener.detach();
        raw->unmapListener.detach();
        raw->commitListener.detach();
        raw->surfaceDestroyListener.detach();
        raw->destroyListener.detach();
        raw->setTitleListener.detach();
        raw->setAppIdListener.detach();
        raw->requestMoveListener.detach();
        raw->requestResizeListener.detach();
        raw->requestMaximizeListener.detach();
        raw->requestFullscreenListener.detach();

        wlr_output* wlOut = raw->output;
        if (m_opView == raw) endInteractiveOp();
        if (m_focused == raw) m_focused = nullptr;

        if (raw->rootTree) {
            wlr_scene_node_destroy(&raw->rootTree->node);
            raw->rootTree = nullptr;
        }
        m_windows.erase(
            std::remove_if(m_windows.begin(), m_windows.end(),
                           [raw](const auto& p) { return p.get() == raw; }),
            m_windows.end());

        if (CompositorOutput* out = m_outputs->findByWlr(wlOut)) {
            relayoutOutput(out);
            ensureValidFocus(out, seat);
        }
        if (m_onStateChanged) m_onStateChanged();
    });

    m_windows.push_back(std::move(view));
}

wm::Rect WorkspaceManager::activeRectFor(const ToplevelView* view, const CompositorOutput* out) const {
    if (view->fullscreen) {
        return boxToRect(out->fullBox);
    }
    return view->floating ? view->floatRect : view->tiledRect;
}

void WorkspaceManager::applyGeometryAndBorders(ToplevelView* view, const wm::Rect& rect) {
    if (!view || !view->rootTree) return;
    wlr_scene_node_set_position(&view->rootTree->node, rect.x, rect.y);

    const wlr_box geo = view->xdgToplevel->base->geometry;
    const int contentW = (geo.width > 0) ? geo.width : rect.width;
    const int contentH = (geo.height > 0) ? geo.height : rect.height;
    const int bw = (view->fullscreen || !m_sceneBordersEnabled) ? 0 : std::max(0, m_config.borderWidth);

    if (bw <= 0 || contentW <= 0 || contentH <= 0) {
        for (int i = 0; i < 4; ++i) {
            if (view->borders[i]) wlr_scene_node_set_enabled(&view->borders[i]->node, false);
        }
        return;
    }

    // top, bottom, left, right
    const int bGeom[4][4] = {
        {-bw, -bw, contentW + 2 * bw, bw},
        {-bw, contentH, contentW + 2 * bw, bw},
        {-bw, 0, bw, contentH},
        {contentW, 0, bw, contentH},
    };
    for (int i = 0; i < 4; ++i) {
        if (!view->borders[i]) continue;
        wlr_scene_node_set_enabled(&view->borders[i]->node, true);
        wlr_scene_node_set_position(&view->borders[i]->node, bGeom[i][0], bGeom[i][1]);
        wlr_scene_rect_set_size(view->borders[i], bGeom[i][2], bGeom[i][3]);
    }
}

void WorkspaceManager::updateBorderColors() {
    auto toF = [](const QColor& c, float out[4]) {
        out[0] = static_cast<float>(c.redF());
        out[1] = static_cast<float>(c.greenF());
        out[2] = static_cast<float>(c.blueF());
        out[3] = 1.0f;
    };
    float active[4]{}, inactive[4]{};
    toF(m_palette.borderActive, active);
    toF(m_palette.borderInactive, inactive);

    for (auto& w : m_windows) {
        const float* col = (w.get() == m_focused) ? active : inactive;
        for (int i = 0; i < 4; ++i) {
            if (w->borders[i]) wlr_scene_rect_set_color(w->borders[i], col);
        }
    }
}

void WorkspaceManager::relayoutOutput(CompositorOutput* out) {
    if (!out || out->fullBox.width <= 0 || out->fullBox.height <= 0) return;

    std::vector<uint64_t> tiledIds;
    for (auto& w : m_windows) {
        if (w->output != out->wl) continue;
        const bool visible = (w->workspace == out->activeWorkspace);
        if (w->rootTree) {
            wlr_scene_node_set_enabled(&w->rootTree->node, visible);
        }
        if (visible && !w->floating && !w->fullscreen) {
            tiledIds.push_back(w->id);
        }
    }

    const wm::Rect usable = boxToRect(out->usableBox.width > 0 ? out->usableBox : out->fullBox);
    const auto layout = wm::LayoutEngine::computeDwindle(
        tiledIds, usable, m_config.gapsInner, m_config.gapsOuter, m_config.dwindleSplitRatio);

    for (const auto& item : layout) {
        for (auto& w : m_windows) {
            if (w->id == item.id) {
                w->tiledRect = item.rect;
                break;
            }
        }
    }

    // Place tiled first, then floating, then fullscreen on top.
    for (int pass = 0; pass < 3; ++pass) {
        for (auto& w : m_windows) {
            if (w->output != out->wl || w->workspace != out->activeWorkspace) continue;
            if (pass == 0 && (w->floating || w->fullscreen)) continue;
            if (pass == 1 && (!w->floating || w->fullscreen)) continue;
            if (pass == 2 && !w->fullscreen) continue;

            const wm::Rect r = activeRectFor(w.get(), out);
            if (w->xdgToplevel && w->xdgToplevel->base->initialized) {
                wlr_xdg_toplevel_set_fullscreen(w->xdgToplevel, w->fullscreen);
                wlr_xdg_toplevel_set_tiled(
                    w->xdgToplevel,
                    (w->floating || w->fullscreen)
                        ? 0
                        : (WLR_EDGE_TOP | WLR_EDGE_BOTTOM | WLR_EDGE_LEFT | WLR_EDGE_RIGHT));
                wlr_xdg_toplevel_set_size(w->xdgToplevel, std::max(64, r.width), std::max(64, r.height));
            }
            applyGeometryAndBorders(w.get(), r);
            if (pass >= 1 && w->rootTree) {
                wlr_scene_node_raise_to_top(&w->rootTree->node);
            }
        }
    }

    if (m_focused && m_focused->output == out->wl &&
        m_focused->workspace == out->activeWorkspace &&
        (m_focused->floating || m_focused->fullscreen) &&
        m_focused->rootTree) {
        wlr_scene_node_raise_to_top(&m_focused->rootTree->node);
    }
    updateBorderColors();
    if (m_outputs) m_outputs->scheduleFrame(out->wl);
}

void WorkspaceManager::relayoutAll() {
    for (const auto& out : m_outputs->outputs()) {
        relayoutOutput(out.get());
    }
}

ToplevelView* WorkspaceManager::toplevelAt(
    double lx,
    double ly,
    wlr_surface** outSurface,
    double* outSx,
    double* outSy) const {
    if (!m_windowLayer) return nullptr;
    wlr_scene_node* node = wlr_scene_node_at(&m_windowLayer->node, lx, ly, outSx, outSy);
    if (!node || node->type != WLR_SCENE_NODE_BUFFER) {
        if (outSurface) *outSurface = nullptr;
        return nullptr;
    }

    wlr_scene_buffer* sceneBuf = wlr_scene_buffer_from_node(node);
    wlr_scene_surface* sceneSurf = wlr_scene_surface_try_from_buffer(sceneBuf);
    if (outSurface) *outSurface = sceneSurf ? sceneSurf->surface : nullptr;

    wlr_scene_tree* tree = node->parent;
    while (tree && !tree->node.data) {
        tree = tree->node.parent;
    }
    return tree ? static_cast<ToplevelView*>(tree->node.data) : nullptr;
}

void WorkspaceManager::focusToplevel(ToplevelView* view, wlr_seat* seat, bool suppressSeatFocus) {
    if (!view || !view->mapped) return;
    if (m_focused && m_focused != view && m_focused->xdgToplevel && m_focused->xdgToplevel->base->initialized) {
        wlr_xdg_toplevel_set_activated(m_focused->xdgToplevel, false);
    }

    m_focused = view;
    if ((view->floating || view->fullscreen) && view->rootTree) {
        wlr_scene_node_raise_to_top(&view->rootTree->node);
    }
    if (view->xdgToplevel->base->initialized) {
        wlr_xdg_toplevel_set_activated(view->xdgToplevel, true);
    }
    updateBorderColors();

    if (!suppressSeatFocus && seat) {
        if (wlr_keyboard* kb = wlr_seat_get_keyboard(seat)) {
            wlr_seat_keyboard_notify_enter(
                seat, view->xdgToplevel->base->surface, kb->keycodes, kb->num_keycodes, &kb->modifiers);
        }
    }
    if (m_outputs) m_outputs->scheduleFrame(view->output);
    if (m_onStateChanged) m_onStateChanged();
}

void WorkspaceManager::ensureValidFocus(CompositorOutput* out, wlr_seat* seat, bool suppressSeatFocus) {
    if (!out) return;
    if (m_focused && m_focused->mapped && m_focused->output == out->wl &&
        m_focused->workspace == out->activeWorkspace) {
        focusToplevel(m_focused, seat, suppressSeatFocus);
        return;
    }
    for (auto it = m_windows.rbegin(); it != m_windows.rend(); ++it) {
        if ((*it)->mapped && (*it)->output == out->wl && (*it)->workspace == out->activeWorkspace) {
            focusToplevel((*it).get(), seat, suppressSeatFocus);
            return;
        }
    }
    m_focused = nullptr;
    updateBorderColors();
    if (!suppressSeatFocus && seat) {
        wlr_seat_keyboard_notify_clear_focus(seat);
    }
}

void WorkspaceManager::switchWorkspace(int ws, wlr_seat* seat, bool suppressSeatFocus) {
    CompositorOutput* out = m_outputs->primaryOutput();
    if (!out) return;
    const int clamped = std::clamp(ws, 1, m_config.workspaceCount);
    if (out->activeWorkspace == clamped) return;

    out->activeWorkspace = clamped;
    relayoutOutput(out);
    ensureValidFocus(out, seat, suppressSeatFocus);
    if (m_onStateChanged) m_onStateChanged();
}

void WorkspaceManager::moveFocusedToWorkspace(int ws, wlr_seat* seat, bool suppressSeatFocus) {
    if (!m_focused) return;
    const int clamped = std::clamp(ws, 1, m_config.workspaceCount);
    m_focused->workspace = clamped;
    CompositorOutput* out = m_outputs->findByWlr(m_focused->output);
    if (!out) out = m_outputs->primaryOutput();
    if (out) {
        relayoutOutput(out);
        ensureValidFocus(out, seat, suppressSeatFocus);
    }
    if (m_onStateChanged) m_onStateChanged();
}

void WorkspaceManager::toggleFloatFocused(wlr_seat* seat) {
    if (!m_focused) return;
    m_focused->floating = !m_focused->floating;
    if (m_focused->floating && !m_focused->floatInitialized) {
        m_focused->floatRect = m_focused->tiledRect;
        m_focused->floatInitialized = true;
    }
    CompositorOutput* out = m_outputs->findByWlr(m_focused->output);
    if (out) relayoutOutput(out);
    focusToplevel(m_focused, seat);
    if (m_onStateChanged) m_onStateChanged();
}

void WorkspaceManager::toggleFullscreenFocused() {
    if (!m_focused) return;
    m_focused->fullscreen = !m_focused->fullscreen;
    if (CompositorOutput* out = m_outputs->findByWlr(m_focused->output)) {
        relayoutOutput(out);
    }
    if (m_onStateChanged) m_onStateChanged();
}

void WorkspaceManager::closeFocused() {
    if (m_focused && m_focused->xdgToplevel) {
        wlr_xdg_toplevel_send_close(m_focused->xdgToplevel);
    }
}

void WorkspaceManager::focusDirection(FocusDirection dir, wlr_seat* seat) {
    CompositorOutput* out = m_focused ? m_outputs->findByWlr(m_focused->output) : m_outputs->primaryOutput();
    if (!out) return;
    if (!m_focused || m_focused->output != out->wl || m_focused->workspace != out->activeWorkspace) {
        ensureValidFocus(out, seat);
        return;
    }

    const wm::Rect a = activeRectFor(m_focused, out);
    const int ax = a.x + a.width / 2;
    const int ay = a.y + a.height / 2;

    ToplevelView* best = nullptr;
    std::tuple<int, int, int, int> bestScore{};

    for (auto& w : m_windows) {
        if (!w->mapped || w.get() == m_focused) continue;
        if (w->output != out->wl || w->workspace != out->activeWorkspace) continue;

        const wm::Rect b = activeRectFor(w.get(), out);
        const int bx = b.x + b.width / 2;
        const int by = b.y + b.height / 2;

        int primaryDelta = 0, perpDelta = 0, edgeDist = 0;
        bool hasOverlap = false;
        switch (dir) {
        case FocusDirection::Left:
            primaryDelta = ax - bx;
            perpDelta = std::abs(by - ay);
            edgeDist = std::max(0, a.x - (b.x + b.width));
            hasOverlap = std::min(a.y + a.height, b.y + b.height) > std::max(a.y, b.y);
            break;
        case FocusDirection::Right:
            primaryDelta = bx - ax;
            perpDelta = std::abs(by - ay);
            edgeDist = std::max(0, b.x - (a.x + a.width));
            hasOverlap = std::min(a.y + a.height, b.y + b.height) > std::max(a.y, b.y);
            break;
        case FocusDirection::Up:
            primaryDelta = ay - by;
            perpDelta = std::abs(bx - ax);
            edgeDist = std::max(0, a.y - (b.y + b.height));
            hasOverlap = std::min(a.x + a.width, b.x + b.width) > std::max(a.x, b.x);
            break;
        case FocusDirection::Down:
            primaryDelta = by - ay;
            perpDelta = std::abs(bx - ax);
            edgeDist = std::max(0, b.y - (a.y + a.height));
            hasOverlap = std::min(a.x + a.width, b.x + b.width) > std::max(a.x, b.x);
            break;
        }
        if (primaryDelta <= 0) continue;
        if (!hasOverlap && primaryDelta < perpDelta) continue;

        const auto score = std::make_tuple(hasOverlap ? 0 : 1, edgeDist, perpDelta, primaryDelta);
        if (!best || score < bestScore) {
            best = w.get();
            bestScore = score;
        }
    }

    if (best) focusToplevel(best, seat);
}

void WorkspaceManager::cycleFocus(wlr_seat* seat) {
    CompositorOutput* out = m_outputs->primaryOutput();
    if (!out || m_windows.size() < 2) return;
    auto it = std::find_if(m_windows.begin(), m_windows.end(),
                           [this](const auto& p) { return p.get() == m_focused; });
    for (size_t step = 1; step <= m_windows.size(); ++step) {
        const size_t base = (it == m_windows.end()) ? 0 : static_cast<size_t>(it - m_windows.begin());
        const size_t idx = (base + step) % m_windows.size();
        auto& w = m_windows[idx];
        if (w->mapped && w->output == out->wl && w->workspace == out->activeWorkspace) {
            focusToplevel(w.get(), seat);
            return;
        }
    }
}

void WorkspaceManager::beginInteractiveMove(ToplevelView* view, double cursorX, double cursorY) {
    if (!view || !view->mapped || view->fullscreen) return;
    if (!view->floating) {
        view->floating = true;
        view->floatRect = view->tiledRect;
        view->floatInitialized = true;
        if (auto* out = m_outputs->findByWlr(view->output)) relayoutOutput(out);
    }
    m_interactiveOp = InteractiveOp::Move;
    m_opView = view;
    m_grabX = cursorX;
    m_grabY = cursorY;
    m_grabRect = view->floatRect;
}

void WorkspaceManager::beginInteractiveResize(ToplevelView* view, uint32_t edges, double cursorX, double cursorY) {
    if (!view || !view->mapped || view->fullscreen) return;
    if (!view->floating) {
        view->floating = true;
        view->floatRect = view->tiledRect;
        view->floatInitialized = true;
        if (auto* out = m_outputs->findByWlr(view->output)) relayoutOutput(out);
    }
    m_interactiveOp = InteractiveOp::Resize;
    m_opView = view;
    m_grabX = cursorX;
    m_grabY = cursorY;
    m_grabRect = view->floatRect;
    m_resizeEdges = edges;
}

void WorkspaceManager::updateInteractiveOp(double cursorX, double cursorY) {
    if (!m_opView) return;
    const int dx = static_cast<int>(std::lround(cursorX - m_grabX));
    const int dy = static_cast<int>(std::lround(cursorY - m_grabY));
    if (m_interactiveOp == InteractiveOp::Move) {
        m_opView->floatRect.x = m_grabRect.x + dx;
        m_opView->floatRect.y = m_grabRect.y + dy;
        applyGeometryAndBorders(m_opView, m_opView->floatRect);
        if (m_outputs) m_outputs->scheduleFrame(m_opView->output);
        return;
    }
    if (m_interactiveOp == InteractiveOp::Resize) {
        wm::Rect r = m_grabRect;
        if (m_resizeEdges & WLR_EDGE_RIGHT) r.width = std::max(160, m_grabRect.width + dx);
        if (m_resizeEdges & WLR_EDGE_BOTTOM) r.height = std::max(120, m_grabRect.height + dy);
        m_opView->floatRect = r;
        if (m_opView->xdgToplevel->base->initialized) {
            wlr_xdg_toplevel_set_size(m_opView->xdgToplevel, r.width, r.height);
        }
        applyGeometryAndBorders(m_opView, r);
        if (m_outputs) m_outputs->scheduleFrame(m_opView->output);
    }
}

void WorkspaceManager::endInteractiveOp() {
    m_interactiveOp = InteractiveOp::None;
    m_opView = nullptr;
}

QJsonObject WorkspaceManager::buildIpcState(const QString& keyboardLayout) const {
    QJsonObject state;
    state.insert(QStringLiteral("type"), QStringLiteral("state"));
    state.insert(QStringLiteral("workspaceCount"), m_config.workspaceCount);
    state.insert(QStringLiteral("keyboardLayout"), keyboardLayout);

    CompositorOutput* out = m_outputs ? m_outputs->primaryOutput() : nullptr;
    state.insert(QStringLiteral("activeWorkspace"), out ? out->activeWorkspace : 1);

    QJsonArray occupied;
    for (int ws = 1; ws <= m_config.workspaceCount; ++ws) {
        bool hasWin = false;
        for (const auto& w : m_windows) {
            if (w->mapped && w->workspace == ws) {
                hasWin = true;
                break;
            }
        }
        occupied.append(hasWin);
    }
    state.insert(QStringLiteral("occupiedWorkspaces"), occupied);

    QString title, appId;
    if (m_focused && m_focused->xdgToplevel) {
        if (m_focused->xdgToplevel->title) title = QString::fromUtf8(m_focused->xdgToplevel->title);
        if (m_focused->xdgToplevel->app_id) appId = QString::fromUtf8(m_focused->xdgToplevel->app_id);
    }
    state.insert(QStringLiteral("activeTitle"), title);
    state.insert(QStringLiteral("activeAppId"), appId);
    state.insert(QStringLiteral("isFloating"), m_focused ? m_focused->floating : false);
    if (m_outputs) {
        state.insert(QStringLiteral("outputs"), m_outputs->outputsJson());
    }
    return state;
}

} // namespace lightwm::comp
