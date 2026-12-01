#include "compositor/WorkspaceManager.hpp"

#include <QJsonArray>
#include <algorithm>
#include <cmath>
#include <tuple>

namespace lightwm::comp {

namespace {

Rect boxToRect(const wlr_box& b) {
    return Rect{b.x, b.y, b.width, b.height};
}

bool shouldFloatX11(const wlr_xwayland_surface* xs) {
    if (!xs) return false;
    if (xs->parent || xs->modal) return true;
    if (wlr_xwayland_surface_has_window_type(xs, WLR_XWAYLAND_NET_WM_WINDOW_TYPE_DIALOG) ||
        wlr_xwayland_surface_has_window_type(xs, WLR_XWAYLAND_NET_WM_WINDOW_TYPE_UTILITY) ||
        wlr_xwayland_surface_has_window_type(xs, WLR_XWAYLAND_NET_WM_WINDOW_TYPE_TOOLBAR) ||
        wlr_xwayland_surface_has_window_type(xs, WLR_XWAYLAND_NET_WM_WINDOW_TYPE_SPLASH)) {
        return true;
    }
    if (xs->size_hints &&
        xs->size_hints->min_width > 0 && xs->size_hints->min_height > 0 &&
        xs->size_hints->min_width == xs->size_hints->max_width &&
        xs->size_hints->min_height == xs->size_hints->max_height) {
        return true;
    }
    return false;
}

} // namespace

wlr_surface* ToplevelView::surface() const {
    if (xdgToplevel && xdgToplevel->base) return xdgToplevel->base->surface;
    if (xsurface) return xsurface->surface;
    return nullptr;
}

QString ToplevelView::titleString() const {
    if (xdgToplevel && xdgToplevel->title) return QString::fromUtf8(xdgToplevel->title);
    if (xsurface && xsurface->title) return QString::fromUtf8(xsurface->title);
    return {};
}

QString ToplevelView::appIdString() const {
    if (xdgToplevel && xdgToplevel->app_id) return QString::fromUtf8(xdgToplevel->app_id);
    if (xsurface && xsurface->wlr_class) return QString::fromUtf8(xsurface->wlr_class);
    return {};
}

wlr_box ToplevelView::contentGeometry(const Rect& fallback) const {
    if (xdgToplevel && xdgToplevel->base && xdgToplevel->base->geometry.width > 0 &&
        xdgToplevel->base->geometry.height > 0) {
        return xdgToplevel->base->geometry;
    }
    if (xsurface && xsurface->width > 0 && xsurface->height > 0) {
        return wlr_box{0, 0, xsurface->width, xsurface->height};
    }
    return wlr_box{0, 0, fallback.width, fallback.height};
}

WorkspaceManager::~WorkspaceManager() {
    shutdown();
}

void WorkspaceManager::shutdown() {
    m_focused = nullptr;
    m_opView = nullptr;
    m_interactiveOp = InteractiveOp::None;
    m_swipeOutput = nullptr;
    m_transitions.clear();
    m_closingAnims.clear();
    m_expiredSnapshotIds.clear();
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

void WorkspaceManager::removeView(ToplevelView* raw, wlr_seat* seat) {
    raw->mapListener.detach();
    raw->unmapListener.detach();
    raw->commitListener.detach();
    raw->surfaceDestroyListener.detach();
    raw->destroyListener.detach();
    raw->associateListener.detach();
    raw->dissociateListener.detach();
    raw->sceneDestroyListener.detach();
    raw->setTitleListener.detach();
    raw->setAppIdListener.detach();
    raw->requestConfigureListener.detach();
    raw->requestMoveListener.detach();
    raw->requestResizeListener.detach();
    raw->requestMaximizeListener.detach();
    raw->requestFullscreenListener.detach();
    raw->requestActivateListener.detach();

    wlr_output* wlOut = raw->output;
    if (raw->mapped) {
        queueClosingAnimation(raw);
    }
    raw->mapped = false;
    raw->geomAnimActive = false;
    const bool keptByClosingAnim = std::any_of(
        m_closingAnims.begin(), m_closingAnims.end(),
        [id = raw->id](const ClosingWindowAnim& c) { return c.viewId == id; });
    if (!keptByClosingAnim) {
        m_expiredSnapshotIds.push_back(raw->id);
    }
    if (m_opView == raw) endInteractiveOp();
    if (m_focused == raw) m_focused = nullptr;

    if (raw->rootTree) {
        wlr_scene_node_destroy(&raw->rootTree->node);
        raw->rootTree = nullptr;
        raw->surfaceTree = nullptr;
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
            raw->snapshotDirty = true;
            CompositorOutput* out = m_outputs->findByWlr(raw->output);
            if (out) {
                applyGeometryAndBorders(raw, activeRectFor(raw, out));
                m_outputs->scheduleFrame(out->wl);
            }
        }
    });

    view->mapListener.attach(&toplevel->base->surface->events.map, [this, raw, seat](void*) {
        raw->mapped = true;
        raw->snapshotDirty = true;
        CompositorOutput* out = m_outputs->findByWlr(raw->output);
        if (!out) out = m_outputs->primaryOutput();
        if (out) {
            raw->output = out->wl;
            if (!raw->floatInitialized) {
                const wlr_box geo = raw->xdgToplevel->base->geometry;
                const int fw = geo.width > 64 ? geo.width : std::max(360, out->usableBox.width / 2);
                const int fh = geo.height > 64 ? geo.height : std::max(260, out->usableBox.height / 2);
                raw->floatRect = Rect{
                    out->usableBox.x + (out->usableBox.width - fw) / 2,
                    out->usableBox.y + (out->usableBox.height - fh) / 2,
                    fw,
                    fh,
                };
                raw->floatInitialized = true;
            }
            // Mark the window as opening before relayout so the layout pass
            // skips its geometry transition (the open animation handles it).
            startOpenAnimation(raw);
            relayoutOutput(out);
            if (raw->workspace == out->activeWorkspace) {
                focusToplevel(raw, seat);
            }
        }
        if (m_onStateChanged) m_onStateChanged();
    });

    view->unmapListener.attach(&toplevel->base->surface->events.unmap, [this, raw, seat](void*) {
        if (raw->mapped) {
            queueClosingAnimation(raw);
        }
        raw->mapped = false;
        raw->geomAnimActive = false;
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
        raw->fullscreen = raw->xdgToplevel->requested.fullscreen;
        if (!raw->xdgToplevel->base->initialized) return;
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
        removeView(raw, seat);
    });

    m_windows.push_back(std::move(view));
}

void WorkspaceManager::addXWaylandSurface(
    wlr_xwayland_surface* xsurface,
    wlr_seat* seat,
    double cursorX,
    double cursorY) {
    if (!xsurface || !m_windowLayer) return;

    auto view = std::make_unique<ToplevelView>();
    view->mgr = this;
    view->id = m_nextId++;
    view->xsurface = xsurface;
    view->rootTree = wlr_scene_tree_create(m_windowLayer);
    view->rootTree->node.data = view.get();

    const float initCol[4] = {0.25f, 0.28f, 0.30f, 1.0f};
    for (int i = 0; i < 4; ++i) {
        view->borders[i] = wlr_scene_rect_create(view->rootTree, 0, 0, initCol);
    }

    CompositorOutput* targetOut = m_outputs->outputAt(cursorX, cursorY);
    if (!targetOut) targetOut = m_outputs->primaryOutput();
    view->output = targetOut ? targetOut->wl : nullptr;
    view->workspace = targetOut ? targetOut->activeWorkspace : 1;
    view->floating = shouldFloatX11(xsurface);
    view->fullscreen = xsurface->fullscreen;

    ToplevelView* raw = view.get();

    view->associateListener.attach(&xsurface->events.associate, [this, raw, seat](void*) {
        if (!raw->xsurface || !raw->xsurface->surface || !raw->rootTree) return;
        raw->surfaceTree = wlr_scene_subsurface_tree_create(raw->rootTree, raw->xsurface->surface);
        if (raw->surfaceTree) {
            raw->sceneDestroyListener.attach(&raw->surfaceTree->node.events.destroy, [raw](void*) {
                raw->sceneDestroyListener.detach();
                raw->surfaceTree = nullptr;
            });
        }

        raw->commitListener.attach(&raw->xsurface->surface->events.commit, [this, raw](void*) {
            if (raw->mapped) {
                raw->snapshotDirty = true;
                if (CompositorOutput* out = m_outputs->findByWlr(raw->output)) {
                    applyGeometryAndBorders(raw, activeRectFor(raw, out));
                    m_outputs->scheduleFrame(out->wl);
                }
            }
        });

        raw->mapListener.attach(&raw->xsurface->surface->events.map, [this, raw, seat](void*) {
            raw->mapped = true;
            raw->snapshotDirty = true;
            raw->floating = shouldFloatX11(raw->xsurface) || raw->floating;
            CompositorOutput* out = m_outputs->findByWlr(raw->output);
            if (!out) out = m_outputs->primaryOutput();
            if (out) {
                raw->output = out->wl;
                if (!raw->floatInitialized) {
                    const int fw = raw->xsurface->width > 64 ? raw->xsurface->width
                                                             : std::max(360, out->usableBox.width / 2);
                    const int fh = raw->xsurface->height > 64 ? raw->xsurface->height
                                                              : std::max(260, out->usableBox.height / 2);
                    raw->floatRect = Rect{
                        out->usableBox.x + (out->usableBox.width - fw) / 2,
                        out->usableBox.y + (out->usableBox.height - fh) / 2,
                        fw,
                        fh,
                    };
                    raw->floatInitialized = true;
                }
                startOpenAnimation(raw);
                relayoutOutput(out);
                if (raw->workspace == out->activeWorkspace) {
                    focusToplevel(raw, seat);
                }
            }
            if (m_onStateChanged) m_onStateChanged();
        });

        raw->unmapListener.attach(&raw->xsurface->surface->events.unmap, [this, raw, seat](void*) {
            if (raw->mapped) {
                queueClosingAnimation(raw);
            }
            raw->mapped = false;
            raw->geomAnimActive = false;
            if (m_opView == raw) endInteractiveOp();
            if (m_focused == raw) m_focused = nullptr;
            if (CompositorOutput* out = m_outputs->findByWlr(raw->output)) {
                relayoutOutput(out);
                ensureValidFocus(out, seat);
            }
            if (m_onStateChanged) m_onStateChanged();
        });
    });

    view->dissociateListener.attach(&xsurface->events.dissociate, [this, raw](void*) {
        raw->mapListener.detach();
        raw->unmapListener.detach();
        raw->commitListener.detach();
        raw->sceneDestroyListener.detach();
        raw->mapped = false;
        if (raw->surfaceTree) {
            wlr_scene_node_destroy(&raw->surfaceTree->node);
            raw->surfaceTree = nullptr;
        }
        if (m_outputs) m_outputs->scheduleFrame(raw->output);
    });

    view->requestConfigureListener.attach(&xsurface->events.request_configure, [this, raw](void* data) {
        auto* ev = static_cast<wlr_xwayland_surface_configure_event*>(data);
        if (!raw->xsurface) return;
        CompositorOutput* out = m_outputs->findByWlr(raw->output);
        if (!out) out = m_outputs->primaryOutput();
        if (!raw->mapped || (raw->floating && !raw->fullscreen)) {
            raw->floatRect = Rect{ev->x, ev->y, std::max<int>(64, ev->width), std::max<int>(64, ev->height)};
            wlr_xwayland_surface_configure(raw->xsurface, ev->x, ev->y, ev->width, ev->height);
            if (raw->mapped && out) {
                applyGeometryAndBorders(raw, activeRectFor(raw, out));
            }
        } else if (out) {
            const Rect r = targetRectFor(raw, out);
            wlr_xwayland_surface_configure(
                raw->xsurface,
                static_cast<int16_t>(r.x), static_cast<int16_t>(r.y),
                static_cast<uint16_t>(std::max(64, r.width)),
                static_cast<uint16_t>(std::max(64, r.height)));
        }
    });

    view->setTitleListener.attach(&xsurface->events.set_title, [this](void*) {
        if (m_onStateChanged) m_onStateChanged();
    });
    view->setAppIdListener.attach(&xsurface->events.set_class, [this](void*) {
        if (m_onStateChanged) m_onStateChanged();
    });
    view->requestActivateListener.attach(&xsurface->events.request_activate, [this, raw, seat](void*) {
        if (raw->mapped) focusToplevel(raw, seat);
    });
    view->requestFullscreenListener.attach(&xsurface->events.request_fullscreen, [this, raw](void*) {
        if (!raw->xsurface) return;
        raw->fullscreen = raw->xsurface->fullscreen;
        if (auto* out = m_outputs->findByWlr(raw->output)) relayoutOutput(out);
        if (m_onStateChanged) m_onStateChanged();
    });
    view->requestMaximizeListener.attach(&xsurface->events.request_maximize, [raw](void*) {
        if (raw->xsurface) {
            wlr_xwayland_surface_set_maximized(raw->xsurface, false, false);
        }
    });
    view->requestMoveListener.attach(&xsurface->events.request_move, [this, raw](void*) {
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
    view->requestResizeListener.attach(&xsurface->events.request_resize, [this, raw](void* data) {
        auto* ev = static_cast<wlr_xwayland_resize_event*>(data);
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

    view->destroyListener.attach(&xsurface->events.destroy, [this, raw, seat](void*) {
        removeView(raw, seat);
    });

    m_windows.push_back(std::move(view));
}

Rect WorkspaceManager::activeRectFor(const ToplevelView* view, const CompositorOutput* out) const {
    if (view->fullscreen) {
        return boxToRect(out->fullBox);
    }
    if (view->floating) {
        return view->floatRect;
    }
    if (view->geomAnimActive) {
        const float t = std::clamp(view->geomAnimProgress, 0.0f, 1.0f);
        auto lerp = [t](int from, int to) {
            return static_cast<int>(std::lround(from + (to - from) * t));
        };
        const Rect& from = view->geomAnimFrom;
        const Rect& to = view->tiledRect;
        return Rect{
            lerp(from.x, to.x),
            lerp(from.y, to.y),
            std::max(1, lerp(from.width, to.width)),
            std::max(1, lerp(from.height, to.height)),
        };
    }
    return view->tiledRect;
}

Rect WorkspaceManager::targetRectFor(const ToplevelView* view, const CompositorOutput* out) const {
    if (view->fullscreen) {
        return boxToRect(out->fullBox);
    }
    return view->floating ? view->floatRect : view->tiledRect;
}

void WorkspaceManager::applyGeometryAndBorders(ToplevelView* view, const Rect& rect) {
    if (!view || !view->rootTree) return;
    wlr_scene_node_set_position(&view->rootTree->node, rect.x, rect.y);

    const wlr_box geo = view->contentGeometry(rect);
    const int contentW = (geo.width > 0) ? geo.width : rect.width;
    const int contentH = (geo.height > 0) ? geo.height : rect.height;
    const int bw = (view->fullscreen || !m_sceneBordersEnabled) ? 0 : std::max(0, m_config.borderWidth);

    if (bw <= 0 || contentW <= 0 || contentH <= 0) {
        for (int i = 0; i < 4; ++i) {
            if (view->borders[i]) wlr_scene_node_set_enabled(&view->borders[i]->node, false);
        }
        return;
    }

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

    const Rect usable = boxToRect(out->usableBox.width > 0 ? out->usableBox : out->fullBox);
    std::vector<int> visibleWorkspaces{out->activeWorkspace};
    if (auto it = m_transitions.find(out->wl);
        it != m_transitions.end() && it->second.mode != WorkspaceTransition::Mode::None) {
        visibleWorkspaces.push_back(it->second.baseWorkspace);
        visibleWorkspaces.push_back(it->second.targetWorkspace);
    }

    for (auto& w : m_windows) {
        if (w->output != out->wl) continue;
        const bool visible = std::find(visibleWorkspaces.begin(), visibleWorkspaces.end(), w->workspace) !=
                             visibleWorkspaces.end();
        if (w->rootTree) {
            wlr_scene_node_set_enabled(&w->rootTree->node, visible);
        }
    }

    for (int ws = 1; ws <= m_config.workspaceCount; ++ws) {
        const bool isVis = std::find(visibleWorkspaces.begin(), visibleWorkspaces.end(), ws) !=
                           visibleWorkspaces.end();
        if (!isVis) continue;

        std::vector<uint64_t> tiledIds;
        for (auto& w : m_windows) {
            if (w->output == out->wl && w->workspace == ws && w->mapped && !w->floating && !w->fullscreen) {
                tiledIds.push_back(w->id);
            }
        }
        const auto layout = LayoutEngine::computeDwindle(
            tiledIds, usable, m_config.gapsInner, m_config.gapsOuter, m_config.dwindleSplitRatio);
        for (const auto& item : layout) {
            for (auto& w : m_windows) {
                if (w->id != item.id) continue;
                const bool changed = w->tiledRect.x != item.rect.x ||
                                     w->tiledRect.y != item.rect.y ||
                                     w->tiledRect.width != item.rect.width ||
                                     w->tiledRect.height != item.rect.height;
                if (changed) {
                    const bool canAnimate = m_config.windowAnimationsEnabled && w->mapped &&
                                            !w->openAnimActive && !w->fullscreen && !w->floating &&
                                            !(m_opView == w.get() && m_interactiveOp != InteractiveOp::None);
                    if (canAnimate) {
                        // Start the layout transition from whatever rect is
                        // currently on screen (handles re-targeting mid-flight).
                        w->geomAnimFrom = activeRectFor(w.get(), out);
                        w->geomAnimActive = true;
                        w->geomAnimProgress = 0.0f;
                        w->geomAnimStart = std::chrono::steady_clock::now();
                    } else {
                        w->geomAnimActive = false;
                    }
                    w->tiledRect = item.rect;
                }
                break;
            }
        }

        for (int pass = 0; pass < 3; ++pass) {
            for (auto& w : m_windows) {
                if (w->output != out->wl || w->workspace != ws) continue;
                if (pass == 0 && (w->floating || w->fullscreen)) continue;
                if (pass == 1 && (!w->floating || w->fullscreen)) continue;
                if (pass == 2 && !w->fullscreen) continue;

                // Client configures always use the final layout target; the
                // geometry animation only affects what is drawn on screen.
                const Rect target = targetRectFor(w.get(), out);
                if (w->xdgToplevel && w->xdgToplevel->base->initialized) {
                    wlr_xdg_toplevel_set_fullscreen(w->xdgToplevel, w->fullscreen);
                    wlr_xdg_toplevel_set_tiled(
                        w->xdgToplevel,
                        (w->floating || w->fullscreen)
                            ? 0
                            : (WLR_EDGE_TOP | WLR_EDGE_BOTTOM | WLR_EDGE_LEFT | WLR_EDGE_RIGHT));
                    wlr_xdg_toplevel_set_size(
                        w->xdgToplevel,
                        std::max(64, target.width), std::max(64, target.height));
                } else if (w->xsurface) {
                    wlr_xwayland_surface_set_fullscreen(w->xsurface, w->fullscreen);
                    wlr_xwayland_surface_configure(
                        w->xsurface,
                        static_cast<int16_t>(target.x), static_cast<int16_t>(target.y),
                        static_cast<uint16_t>(std::max(64, target.width)),
                        static_cast<uint16_t>(std::max(64, target.height)));
                }
                applyGeometryAndBorders(w.get(), activeRectFor(w.get(), out));
                if (pass >= 1 && w->rootTree) {
                    wlr_scene_node_raise_to_top(&w->rootTree->node);
                }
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
    if (m_onOutputFullscreen) {
        m_onOutputFullscreen(out->wl, hasFullscreenOnOutput(out));
    }
    if (m_outputs) m_outputs->scheduleFrame(out->wl);
}

bool WorkspaceManager::hasFullscreenOnOutput(const CompositorOutput* out) const {
    if (!out) return false;
    for (const auto& w : m_windows) {
        if (w->mapped && w->fullscreen && w->output == out->wl && w->workspace == out->activeWorkspace) {
            return true;
        }
    }
    return false;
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
    auto* view = tree ? static_cast<ToplevelView*>(tree->node.data) : nullptr;
    if (view && m_outputs) {
        if (CompositorOutput* out = m_outputs->findByWlr(view->output)) {
            if (view->workspace != out->activeWorkspace) {
                if (outSurface) *outSurface = nullptr;
                return nullptr;
            }
        }
    }
    return view;
}

void WorkspaceManager::focusToplevel(ToplevelView* view, wlr_seat* seat, bool suppressSeatFocus) {
    if (!view || !view->mapped) return;
    if (m_focused && m_focused != view) {
        if (m_focused->xdgToplevel && m_focused->xdgToplevel->base->initialized) {
            wlr_xdg_toplevel_set_activated(m_focused->xdgToplevel, false);
        } else if (m_focused->xsurface) {
            wlr_xwayland_surface_activate(m_focused->xsurface, false);
        }
    }

    m_focused = view;
    if ((view->floating || view->fullscreen) && view->rootTree) {
        wlr_scene_node_raise_to_top(&view->rootTree->node);
    }
    if (view->xdgToplevel && view->xdgToplevel->base->initialized) {
        wlr_xdg_toplevel_set_activated(view->xdgToplevel, true);
    } else if (view->xsurface) {
        wlr_xwayland_surface_activate(view->xsurface, true);
        wlr_xwayland_surface_restack(view->xsurface, nullptr, XCB_STACK_MODE_ABOVE);
    }
    updateBorderColors();

    if (!suppressSeatFocus && seat) {
        if (wlr_surface* surf = view->surface()) {
            if (wlr_keyboard* kb = wlr_seat_get_keyboard(seat)) {
                wlr_seat_keyboard_notify_enter(
                    seat, surf, kb->keycodes, kb->num_keycodes, &kb->modifiers);
            }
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

double WorkspaceManager::easeOutCubic(double t) {
    const double clamped = std::clamp(t, 0.0, 1.0);
    const double inv = 1.0 - clamped;
    return 1.0 - inv * inv * inv;
}

double WorkspaceManager::evaluateAnimCurve(const QString& curveSpec, double t) {
    const double clamped = std::clamp(t, 0.0, 1.0);
    if (clamped <= 0.0 || clamped >= 1.0) return clamped;

    const QString spec = curveSpec.trimmed().toLower();
    if (spec == QStringLiteral("linear")) return clamped;

    double x1 = 0.64, y1 = 0.0, x2 = 0.88, y2 = 0.22; // Default "ease-in": slow start, fast end
    if (spec == QStringLiteral("ease-in-quint")) {
        x1 = 0.75; y1 = 0.0; x2 = 0.95; y2 = 0.15;
    } else if (spec == QStringLiteral("ease-out")) {
        x1 = 0.16; y1 = 1.0; x2 = 0.30; y2 = 1.0;
    } else if (spec == QStringLiteral("ease-in-out")) {
        x1 = 0.45; y1 = 0.0; x2 = 0.55; y2 = 1.0;
    } else if (spec.contains(QLatin1Char(','))) {
        const QStringList parts = spec.split(QLatin1Char(','), Qt::SkipEmptyParts);
        if (parts.size() == 4) {
            bool ok0 = false, ok1 = false, ok2 = false, ok3 = false;
            const double px1 = parts[0].trimmed().toDouble(&ok0);
            const double py1 = parts[1].trimmed().toDouble(&ok1);
            const double px2 = parts[2].trimmed().toDouble(&ok2);
            const double py2 = parts[3].trimmed().toDouble(&ok3);
            if (ok0 && ok1 && ok2 && ok3) {
                x1 = std::clamp(px1, 0.0, 1.0);
                y1 = std::clamp(py1, -0.5, 1.5);
                x2 = std::clamp(px2, 0.0, 1.0);
                y2 = std::clamp(py2, -0.5, 1.5);
            }
        }
    }

    auto sampleX = [x1, x2](double u) {
        const double inv = 1.0 - u;
        return 3.0 * inv * inv * u * x1 + 3.0 * inv * u * u * x2 + u * u * u;
    };
    auto sampleY = [y1, y2](double u) {
        const double inv = 1.0 - u;
        return 3.0 * inv * inv * u * y1 + 3.0 * inv * u * u * y2 + u * u * u;
    };
    auto slopeX = [x1, x2](double u) {
        const double inv = 1.0 - u;
        return 3.0 * inv * inv * x1 + 6.0 * inv * u * (x2 - x1) + 3.0 * u * u * (1.0 - x2);
    };

    double lo = 0.0, hi = 1.0, u = clamped;
    for (int i = 0; i < 6; ++i) {
        const double err = sampleX(u) - clamped;
        if (std::abs(err) < 1e-5) break;
        if (err < 0.0) lo = u;
        else hi = u;
        const double dx = slopeX(u);
        if (dx > 1e-5) {
            const double next = u - err / dx;
            u = (next > lo && next < hi) ? next : 0.5 * (lo + hi);
        } else {
            u = 0.5 * (lo + hi);
        }
    }
    return sampleY(u);
}

void WorkspaceManager::startOpenAnimation(ToplevelView* view) {
    if (!view || !m_config.windowAnimationsEnabled) {
        if (view) {
            view->openAnimActive = false;
            view->openAnimProgress = 1.0f;
        }
        return;
    }
    view->openAnimActive = true;
    view->openAnimProgress = 0.0f;
    view->openAnimStart = std::chrono::steady_clock::now();
    if (m_outputs) m_outputs->scheduleFrame(view->output);
}

void WorkspaceManager::queueClosingAnimation(ToplevelView* view) {
    if (!view || !m_config.windowAnimationsEnabled || view->fullscreen) return;
    const bool exists = std::any_of(
        m_closingAnims.begin(), m_closingAnims.end(),
        [id = view->id](const ClosingWindowAnim& c) { return c.viewId == id; });
    if (exists) return;

    CompositorOutput* out = m_outputs ? m_outputs->findByWlr(view->output) : nullptr;
    if (!out) out = m_outputs ? m_outputs->primaryOutput() : nullptr;
    if (!out) return;

    const Rect r = activeRectFor(view, out);
    const wlr_box geo = view->contentGeometry(r);
    const int cw = (geo.width > 0) ? geo.width : r.width;
    const int ch = (geo.height > 0) ? geo.height : r.height;
    if (cw <= 0 || ch <= 0) return;

    float opacity = (view == m_focused)
                        ? static_cast<float>(m_config.activeWindowOpacity)
                        : static_cast<float>(m_config.inactiveWindowOpacity);
    const QString appId = view->appIdString().toLower();
    for (const char* k : {"kitty", "foot", "alacritty", "wezterm", "ghostty", "konsole", "xterm"}) {
        if (appId.contains(QLatin1String(k))) {
            opacity = std::min(opacity, static_cast<float>(m_config.terminalOpacity));
            break;
        }
    }

    ClosingWindowAnim anim;
    anim.viewId = view->id;
    anim.output = out->wl;
    anim.workspace = view->workspace;
    anim.rect = r;
    anim.contentW = cw;
    anim.contentH = ch;
    anim.baseOpacity = opacity;
    anim.radiusPx = static_cast<float>(std::max(0, m_config.cornerRadius));
    anim.focused = (view == m_focused);
    anim.progress = 0.0f;
    anim.animStart = std::chrono::steady_clock::now();
    anim.durationMs = std::clamp(m_config.windowAnimDurationMs, 80, 800);
    m_closingAnims.push_back(anim);
    if (m_outputs) m_outputs->scheduleFrame(out->wl);
}

std::vector<uint64_t> WorkspaceManager::takeExpiredSnapshotIds() {
    std::vector<uint64_t> out;
    out.swap(m_expiredSnapshotIds);
    return out;
}

void WorkspaceManager::switchWorkspace(int ws, wlr_seat* seat, bool suppressSeatFocus) {
    CompositorOutput* out = m_outputs->primaryOutput();
    if (!out) return;
    const int clamped = std::clamp(ws, 1, m_config.workspaceCount);
    if (out->activeWorkspace == clamped) return;

    const int prevWs = out->activeWorkspace;
    out->activeWorkspace = clamped;

    WorkspaceTransition& tr = m_transitions[out->wl];
    tr.mode = WorkspaceTransition::Mode::Animating;
    tr.baseWorkspace = prevWs;
    tr.targetWorkspace = clamped;
    tr.direction = (clamped > prevWs) ? 1 : -1;
    tr.startProgress = 0.0;
    tr.currentProgress = 0.0;
    tr.committingTarget = true;
    tr.animStart = std::chrono::steady_clock::now();
    tr.durationMs = 240;

    relayoutOutput(out);
    ensureValidFocus(out, seat, suppressSeatFocus);
    if (m_onStateChanged) m_onStateChanged();
}

void WorkspaceManager::beginSwipeGesture(double cursorX, double cursorY) {
    CompositorOutput* out = m_outputs ? m_outputs->outputAt(cursorX, cursorY) : nullptr;
    if (!out && m_outputs) out = m_outputs->primaryOutput();
    if (!out) return;

    m_swipeOutput = out->wl;
    WorkspaceTransition& tr = m_transitions[out->wl];
    tr.mode = WorkspaceTransition::Mode::InteractiveSwipe;
    tr.baseWorkspace = out->activeWorkspace;
    tr.targetWorkspace = out->activeWorkspace;
    tr.direction = 0;
    tr.startProgress = 0.0;
    tr.currentProgress = 0.0;
    tr.committingTarget = false;
}

void WorkspaceManager::updateSwipeGesture(double totalDx, double totalDy) {
    CompositorOutput* out = (m_swipeOutput && m_outputs) ? m_outputs->findByWlr(m_swipeOutput) : nullptr;
    if (!out) return;
    if (std::abs(totalDy) > std::abs(totalDx) * 1.4 && std::abs(totalDx) < 20.0) {
        return;
    }

    WorkspaceTransition& tr = m_transitions[out->wl];
    if (tr.mode != WorkspaceTransition::Mode::InteractiveSwipe) return;

    // Swiping left (dx < 0) pulls next workspace from the right edge (+1).
    constexpr double kSwipeSpan = 320.0;
    const double signedNorm = -totalDx / kSwipeSpan;
    const int dir = (signedNorm >= 0.0) ? 1 : -1;
    const int candidate = tr.baseWorkspace + dir;
    const int prevTarget = tr.targetWorkspace;

    tr.direction = dir;
    if (candidate >= 1 && candidate <= m_config.workspaceCount) {
        tr.targetWorkspace = candidate;
        tr.currentProgress = std::clamp(std::abs(signedNorm), 0.0, 1.0);
    } else {
        // Elastic edge feedback when already at first or last workspace.
        tr.targetWorkspace = tr.baseWorkspace;
        tr.currentProgress = std::clamp(std::abs(signedNorm) * 0.22, 0.0, 0.22);
    }

    if (prevTarget != tr.targetWorkspace) {
        relayoutOutput(out);
    }
    m_outputs->scheduleFrame(out->wl);
}

void WorkspaceManager::endSwipeGesture(bool cancelled, wlr_seat* seat, bool suppressSeatFocus) {
    CompositorOutput* out = (m_swipeOutput && m_outputs) ? m_outputs->findByWlr(m_swipeOutput) : nullptr;
    m_swipeOutput = nullptr;
    if (!out) return;

    WorkspaceTransition& tr = m_transitions[out->wl];
    if (tr.mode != WorkspaceTransition::Mode::InteractiveSwipe) return;

    constexpr double kCommitThreshold = 0.20;
    const bool commit = !cancelled && tr.targetWorkspace != tr.baseWorkspace &&
                        tr.currentProgress >= kCommitThreshold;

    tr.mode = WorkspaceTransition::Mode::Animating;
    tr.startProgress = tr.currentProgress;
    tr.animStart = std::chrono::steady_clock::now();

    if (commit) {
        tr.committingTarget = true;
        tr.durationMs = std::max(80, static_cast<int>((1.0 - tr.currentProgress) * 240.0));
        out->activeWorkspace = tr.targetWorkspace;
        relayoutOutput(out);
        ensureValidFocus(out, seat, suppressSeatFocus);
        if (m_onStateChanged) m_onStateChanged();
    } else {
        tr.committingTarget = false;
        tr.durationMs = std::max(70, static_cast<int>(tr.currentProgress * 200.0));
        m_outputs->scheduleFrame(out->wl);
    }
}

void WorkspaceManager::stepAnimations(CompositorOutput* out) {
    if (!out) return;
    const auto now = std::chrono::steady_clock::now();

    if (auto it = m_transitions.find(out->wl);
        it != m_transitions.end() && it->second.mode == WorkspaceTransition::Mode::Animating) {
        WorkspaceTransition& tr = it->second;
        const double elapsedMs =
            std::chrono::duration<double, std::milli>(now - tr.animStart).count();
        const double rawU = (tr.durationMs > 0) ? (elapsedMs / static_cast<double>(tr.durationMs)) : 1.0;
        const double eased = easeOutCubic(rawU);

        if (tr.committingTarget) {
            tr.currentProgress = tr.startProgress + (1.0 - tr.startProgress) * eased;
        } else {
            tr.currentProgress = tr.startProgress * (1.0 - eased);
        }

        if (rawU >= 1.0) {
            tr.mode = WorkspaceTransition::Mode::None;
            tr.currentProgress = 0.0;
            tr.baseWorkspace = out->activeWorkspace;
            tr.targetWorkspace = out->activeWorkspace;
            tr.direction = 0;
            relayoutOutput(out);
        }
    }

    const int dur = std::clamp(m_config.windowAnimDurationMs, 80, 800);
    for (auto& w : m_windows) {
        if (w->output != out->wl || !w->openAnimActive) continue;
        const double elapsedMs =
            std::chrono::duration<double, std::milli>(now - w->openAnimStart).count();
        const double rawU = elapsedMs / static_cast<double>(dur);
        if (rawU >= 1.0) {
            w->openAnimActive = false;
            w->openAnimProgress = 1.0f;
        } else {
            w->openAnimProgress = static_cast<float>(evaluateAnimCurve(m_config.windowAnimCurve, rawU));
        }
    }

    // Animate tiled layout changes (window opened/closed next to this one).
    for (auto& w : m_windows) {
        if (w->output != out->wl || !w->geomAnimActive) continue;
        const double elapsedMs =
            std::chrono::duration<double, std::milli>(now - w->geomAnimStart).count();
        const double rawU = elapsedMs / static_cast<double>(dur);
        if (rawU >= 1.0) {
            w->geomAnimActive = false;
            w->geomAnimProgress = 1.0f;
        } else {
            w->geomAnimProgress = static_cast<float>(evaluateAnimCurve(m_config.windowAnimCurve, rawU));
        }
        // Keep the scene node in sync with the interpolated rect so hit
        // testing and the renderer agree on the window's position.
        applyGeometryAndBorders(w.get(), activeRectFor(w.get(), out));
    }

    for (auto it = m_closingAnims.begin(); it != m_closingAnims.end();) {
        if (it->output != out->wl) {
            ++it;
            continue;
        }
        const double elapsedMs =
            std::chrono::duration<double, std::milli>(now - it->animStart).count();
        const double rawU = (it->durationMs > 0) ? (elapsedMs / static_cast<double>(it->durationMs)) : 1.0;
        if (rawU >= 1.0) {
            m_expiredSnapshotIds.push_back(it->viewId);
            it = m_closingAnims.erase(it);
        } else {
            it->progress = static_cast<float>(evaluateAnimCurve(m_config.windowAnimCurve, rawU));
            ++it;
        }
    }
}

bool WorkspaceManager::hasActiveTransition(const CompositorOutput* out) const {
    if (!out) return false;
    auto it = m_transitions.find(out->wl);
    if (it != m_transitions.end() && it->second.mode != WorkspaceTransition::Mode::None) {
        return true;
    }
    for (const auto& w : m_windows) {
        if (w->output == out->wl && w->mapped && (w->openAnimActive || w->geomAnimActive)) {
            return true;
        }
    }
    for (const auto& c : m_closingAnims) {
        if (c.output == out->wl) {
            return true;
        }
    }
    return false;
}

bool WorkspaceManager::isWorkspaceVisible(const CompositorOutput* out, int ws) const {
    if (!out) return false;
    if (ws == out->activeWorkspace) return true;
    auto it = m_transitions.find(out->wl);
    if (it == m_transitions.end() || it->second.mode == WorkspaceTransition::Mode::None) {
        return false;
    }
    return ws == it->second.baseWorkspace || ws == it->second.targetWorkspace;
}

float WorkspaceManager::workspaceShiftLogicalX(const CompositorOutput* out, int ws) const {
    if (!out) return 0.0f;
    auto it = m_transitions.find(out->wl);
    if (it == m_transitions.end() || it->second.mode == WorkspaceTransition::Mode::None) {
        return 0.0f;
    }
    const WorkspaceTransition& tr = it->second;
    const float width = static_cast<float>(std::max(1, out->fullBox.width));
    const double p = tr.currentProgress;

    if (ws == tr.baseWorkspace) {
        return static_cast<float>(-tr.direction * p * width);
    }
    if (ws == tr.targetWorkspace && tr.targetWorkspace != tr.baseWorkspace) {
        return static_cast<float>(tr.direction * (1.0 - p) * width);
    }
    return 0.0f;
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
    m_focused->geomAnimActive = false;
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
    m_focused->geomAnimActive = false;
    m_focused->fullscreen = !m_focused->fullscreen;
    if (CompositorOutput* out = m_outputs->findByWlr(m_focused->output)) {
        relayoutOutput(out);
    }
    if (m_onStateChanged) m_onStateChanged();
}

void WorkspaceManager::closeFocused() {
    if (!m_focused) return;
    if (m_focused->xdgToplevel) {
        wlr_xdg_toplevel_send_close(m_focused->xdgToplevel);
    } else if (m_focused->xsurface) {
        wlr_xwayland_surface_close(m_focused->xsurface);
    }
}

void WorkspaceManager::focusDirection(FocusDirection dir, wlr_seat* seat) {
    CompositorOutput* out = m_focused ? m_outputs->findByWlr(m_focused->output) : m_outputs->primaryOutput();
    if (!out) return;
    if (!m_focused || m_focused->output != out->wl || m_focused->workspace != out->activeWorkspace) {
        ensureValidFocus(out, seat);
        return;
    }

    const Rect a = activeRectFor(m_focused, out);
    const int ax = a.x + a.width / 2;
    const int ay = a.y + a.height / 2;

    ToplevelView* best = nullptr;
    std::tuple<int, int, int, int> bestScore{};

    for (auto& w : m_windows) {
        if (!w->mapped || w.get() == m_focused) continue;
        if (w->output != out->wl || w->workspace != out->activeWorkspace) continue;

        const Rect b = activeRectFor(w.get(), out);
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

void WorkspaceManager::cycleFocus(wlr_seat* seat, bool reverse) {
    CompositorOutput* out = m_focused ? m_outputs->findByWlr(m_focused->output) : nullptr;
    if (!out) out = m_outputs->primaryOutput();
    if (!out || m_windows.empty()) return;

    auto it = std::find_if(m_windows.begin(), m_windows.end(),
                           [this](const auto& p) { return p.get() == m_focused; });
    const size_t n = m_windows.size();
    const size_t base = (it == m_windows.end()) ? 0 : static_cast<size_t>(it - m_windows.begin());

    for (size_t step = 1; step <= n; ++step) {
        const size_t idx = reverse
                               ? (base + n - (step % n)) % n
                               : (base + step) % n;
        auto& w = m_windows[idx];
        if (w->mapped && w->output == out->wl && w->workspace == out->activeWorkspace &&
            (w.get() != m_focused || it == m_windows.end())) {
            focusToplevel(w.get(), seat);
            return;
        }
    }
}

void WorkspaceManager::beginInteractiveMove(ToplevelView* view, double cursorX, double cursorY) {
    if (!view || !view->mapped || view->fullscreen) return;
    view->geomAnimActive = false;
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
    view->geomAnimActive = false;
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
        if (m_opView->xsurface) {
            wlr_xwayland_surface_configure(
                m_opView->xsurface,
                static_cast<int16_t>(m_opView->floatRect.x),
                static_cast<int16_t>(m_opView->floatRect.y),
                static_cast<uint16_t>(std::max(64, m_opView->floatRect.width)),
                static_cast<uint16_t>(std::max(64, m_opView->floatRect.height)));
        }
        if (m_outputs) m_outputs->scheduleFrame(m_opView->output);
        return;
    }
    if (m_interactiveOp == InteractiveOp::Resize) {
        Rect r = m_grabRect;
        if (m_resizeEdges & WLR_EDGE_RIGHT) r.width = std::max(160, m_grabRect.width + dx);
        if (m_resizeEdges & WLR_EDGE_BOTTOM) r.height = std::max(120, m_grabRect.height + dy);
        m_opView->floatRect = r;
        if (m_opView->xdgToplevel && m_opView->xdgToplevel->base->initialized) {
            wlr_xdg_toplevel_set_size(m_opView->xdgToplevel, r.width, r.height);
        } else if (m_opView->xsurface) {
            wlr_xwayland_surface_configure(
                m_opView->xsurface,
                static_cast<int16_t>(r.x), static_cast<int16_t>(r.y),
                static_cast<uint16_t>(r.width), static_cast<uint16_t>(r.height));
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
    if (m_focused) {
        title = m_focused->titleString();
        appId = m_focused->appIdString();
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
