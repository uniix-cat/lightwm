#include "compositor/LayerShell.hpp"

#include <algorithm>

namespace lightwm::comp {

LayerShellController::~LayerShellController() {
    shutdown();
}

void LayerShellController::shutdown() {
    m_newSurfaceListener.detach();
    m_surfaces.clear();
    m_fullscreenOutputs.clear();
    m_shell = nullptr;
}

bool LayerShellController::init(
    wl_display* display,
    wlr_scene_tree* bgLayer,
    wlr_scene_tree* bottomLayer,
    wlr_scene_tree* topLayer,
    wlr_scene_tree* overlayLayer,
    OutputLookupFn ensureOutput,
    OutputBoxFn getFullBox,
    UsableAreaFn onUsableArea,
    FocusFn onExclusiveFocus,
    FrameScheduleFn onScheduleFrame) {
    m_bgLayer = bgLayer;
    m_bottomLayer = bottomLayer;
    m_topLayer = topLayer;
    m_overlayLayer = overlayLayer;
    m_ensureOutput = std::move(ensureOutput);
    m_getFullBox = std::move(getFullBox);
    m_onUsableArea = std::move(onUsableArea);
    m_onExclusiveFocus = std::move(onExclusiveFocus);
    m_onScheduleFrame = std::move(onScheduleFrame);

    m_shell = wlr_layer_shell_v1_create(display, 4);
    if (!m_shell) return false;

    m_newSurfaceListener.attach(&m_shell->events.new_surface, [this](void* data) {
        onNewLayerSurface(static_cast<wlr_layer_surface_v1*>(data));
    });
    return true;
}

wlr_scene_tree* LayerShellController::treeForLayer(zwlr_layer_shell_v1_layer layer) const {
    switch (layer) {
    case ZWLR_LAYER_SHELL_V1_LAYER_BACKGROUND:
        return m_bgLayer;
    case ZWLR_LAYER_SHELL_V1_LAYER_BOTTOM:
        return m_bottomLayer;
    case ZWLR_LAYER_SHELL_V1_LAYER_TOP:
        return m_topLayer;
    case ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY:
        return m_overlayLayer;
    }
    return m_topLayer;
}

void LayerShellController::onNewLayerSurface(wlr_layer_surface_v1* surface) {
    if (!surface) return;
    if (!surface->output && m_ensureOutput) {
        surface->output = m_ensureOutput(nullptr);
    }
    if (!surface->output) {
        wlr_layer_surface_v1_destroy(surface);
        return;
    }

    wlr_scene_tree* targetTree = treeForLayer(surface->pending.layer);
    wlr_scene_layer_surface_v1* sceneLayer = wlr_scene_layer_surface_v1_create(targetTree, surface);
    if (!sceneLayer) {
        wlr_layer_surface_v1_destroy(surface);
        return;
    }

    auto item = std::make_unique<LayerSurfaceItem>();
    item->wl = surface;
    item->sceneLayer = sceneLayer;
    item->popupLayer = m_overlayLayer ? m_overlayLayer : targetTree;
    surface->data = item.get();
    sceneLayer->tree->node.data = item.get();

    LayerSurfaceItem* raw = item.get();

    item->commitListener.attach(&surface->surface->events.commit, [this, raw](void*) {
        if (!raw->wl || !raw->wl->output) return;
        if (raw->wl->current.committed & WLR_LAYER_SURFACE_V1_STATE_LAYER) {
            wlr_scene_tree* nextTree = treeForLayer(raw->wl->current.layer);
            if (nextTree && raw->sceneLayer && raw->sceneLayer->tree->node.parent != nextTree) {
                wlr_scene_node_reparent(&raw->sceneLayer->tree->node, nextTree);
            }
            syncTopLayerVisibility(raw->wl->output);
        }
        if (raw->wl->initialized && (raw->wl->initial_commit || raw->wl->current.committed != 0)) {
            arrangeOutput(raw->wl->output);
        }
        if (raw->mapped && m_onExclusiveFocus) {
            m_onExclusiveFocus(activeExclusiveSurface());
        }
        if (m_onScheduleFrame) {
            m_onScheduleFrame(raw->wl->output);
        }
    });

    item->mapListener.attach(&surface->surface->events.map, [this, raw](void*) {
        raw->mapped = true;
        arrangeOutput(raw->wl->output);
        if (m_onExclusiveFocus) {
            m_onExclusiveFocus(activeExclusiveSurface());
        }
    });

    item->unmapListener.attach(&surface->surface->events.unmap, [this, raw](void*) {
        raw->mapped = false;
        arrangeOutput(raw->wl->output);
        if (m_onExclusiveFocus) {
            m_onExclusiveFocus(activeExclusiveSurface());
        }
    });

    item->newPopupListener.attach(&surface->events.new_popup, [this, raw](void* data) {
        onNewPopup(raw, static_cast<wlr_xdg_popup*>(data));
    });

    item->surfaceDestroyListener.attach(&surface->surface->events.destroy, [raw](void*) {
        raw->mapListener.detach();
        raw->unmapListener.detach();
        raw->commitListener.detach();
        raw->surfaceDestroyListener.detach();
    });

    item->destroyListener.attach(&surface->events.destroy, [this, raw](void*) {
        wlr_output* out = raw->wl ? raw->wl->output : nullptr;
        raw->mapListener.detach();
        raw->unmapListener.detach();
        raw->commitListener.detach();
        raw->surfaceDestroyListener.detach();
        raw->newPopupListener.detach();
        raw->destroyListener.detach();
        m_surfaces.erase(
            std::remove_if(m_surfaces.begin(), m_surfaces.end(),
                           [raw](const auto& p) { return p.get() == raw; }),
            m_surfaces.end());
        if (out) arrangeOutput(out);
        if (m_onExclusiveFocus) m_onExclusiveFocus(activeExclusiveSurface());
    });

    wlr_output* surfaceOutput = surface->output;
    m_surfaces.push_back(std::move(item));
    syncTopLayerVisibility(surfaceOutput);
    if (surface->initialized) {
        arrangeOutput(surfaceOutput);
    }
}

void LayerShellController::onNewPopup(LayerSurfaceItem* parent, wlr_xdg_popup* popup) {
    if (!parent || !popup || !popup->base || !parent->sceneLayer) return;
    wlr_scene_tree* popupTree = wlr_scene_xdg_surface_create(parent->sceneLayer->tree, popup->base);
    popup->base->data = popupTree;

    auto* item = new LayerPopupItem{
        .popup = popup,
        .sceneTree = popupTree,
    };
    item->commitListener.attach(&popup->base->surface->events.commit, [item](void*) {
        if (item->popup->base->initial_commit) {
            wlr_xdg_surface_schedule_configure(item->popup->base);
        }
    });
    item->surfaceDestroyListener.attach(&popup->base->surface->events.destroy, [item](void*) {
        item->commitListener.detach();
        item->surfaceDestroyListener.detach();
    });
    item->destroyListener.attach(&popup->events.destroy, [item](void*) {
        item->commitListener.detach();
        item->surfaceDestroyListener.detach();
        item->destroyListener.detach();
        delete item;
    });
}

void LayerShellController::arrangeOutput(wlr_output* output) {
    if (!output || !m_getFullBox) return;
    const wlr_box fullBox = m_getFullBox(output);
    if (fullBox.width <= 0 || fullBox.height <= 0) return;

    wlr_box usableBox = fullBox;
    const zwlr_layer_shell_v1_layer order[4] = {
        ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY,
        ZWLR_LAYER_SHELL_V1_LAYER_TOP,
        ZWLR_LAYER_SHELL_V1_LAYER_BOTTOM,
        ZWLR_LAYER_SHELL_V1_LAYER_BACKGROUND,
    };

    // Two passes per wlroots convention: exclusive zones first, then remaining surfaces.
    for (int pass = 0; pass < 2; ++pass) {
        const bool wantExclusive = (pass == 0);
        for (zwlr_layer_shell_v1_layer layer : order) {
            for (auto& s : m_surfaces) {
                if (!s->wl || s->wl->output != output || !s->sceneLayer) continue;
                if (s->wl->current.layer != layer) continue;
                const bool isExclusive = s->wl->current.exclusive_zone > 0;
                if (isExclusive != wantExclusive) continue;
                wlr_scene_layer_surface_v1_configure(s->sceneLayer, &fullBox, &usableBox);
            }
        }
    }

    if (m_onUsableArea) {
        m_onUsableArea(output, usableBox);
    }
    syncTopLayerVisibility(output);
    if (m_onScheduleFrame) {
        m_onScheduleFrame(output);
    }
}

bool LayerShellController::setOutputFullscreen(wlr_output* output, bool fullscreen) {
    if (!output) return false;
    const bool wasFullscreen = m_fullscreenOutputs.contains(output);
    if (fullscreen) {
        m_fullscreenOutputs.insert(output);
    } else {
        m_fullscreenOutputs.erase(output);
    }
    syncTopLayerVisibility(output);
    const bool changed = (wasFullscreen != fullscreen);
    if (changed && m_onScheduleFrame) {
        m_onScheduleFrame(output);
    }
    return changed;
}

void LayerShellController::syncTopLayerVisibility(wlr_output* output) {
    if (!output) return;
    const bool hideTop = m_fullscreenOutputs.contains(output);
    for (auto& s : m_surfaces) {
        if (!s->wl || s->wl->output != output || !s->sceneLayer) continue;
        const bool isTop = s->wl->current.layer == ZWLR_LAYER_SHELL_V1_LAYER_TOP ||
                           s->sceneLayer->tree->node.parent == m_topLayer;
        wlr_scene_node_set_enabled(&s->sceneLayer->tree->node, !(hideTop && isTop));
    }
}

wlr_surface* LayerShellController::surfaceAt(
    double lx,
    double ly,
    bool overlayAndTopOnly,
    double* outSx,
    double* outSy,
    bool* outKeyboardInteractive) const {
    wlr_scene_tree* candidates[4] = {m_overlayLayer, m_topLayer, m_bottomLayer, m_bgLayer};
    const int count = overlayAndTopOnly ? 2 : 4;
    for (int i = 0; i < count; ++i) {
        wlr_scene_tree* root = candidates[i];
        if (!root) continue;
        double sx = 0.0, sy = 0.0;
        wlr_scene_node* node = wlr_scene_node_at(&root->node, lx, ly, &sx, &sy);
        if (!node || node->type != WLR_SCENE_NODE_BUFFER) continue;

        wlr_scene_buffer* buf = wlr_scene_buffer_from_node(node);
        wlr_scene_surface* surf = wlr_scene_surface_try_from_buffer(buf);
        if (!surf || !surf->surface) continue;

        if (outSx) *outSx = sx;
        if (outSy) *outSy = sy;
        if (outKeyboardInteractive) {
            bool acceptsKb = false;
            wlr_scene_tree* t = node->parent;
            while (t && !t->node.data) t = t->node.parent;
            if (t && t->node.data) {
                auto* item = static_cast<LayerSurfaceItem*>(t->node.data);
                if (item->wl) {
                    acceptsKb = item->wl->current.keyboard_interactive !=
                                ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_NONE;
                }
            }
            *outKeyboardInteractive = acceptsKb;
        }
        return surf->surface;
    }
    return nullptr;
}

wlr_surface* LayerShellController::activeExclusiveSurface() const {
    for (int layer : {ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY, ZWLR_LAYER_SHELL_V1_LAYER_TOP}) {
        for (auto it = m_surfaces.rbegin(); it != m_surfaces.rend(); ++it) {
            const auto& s = *it;
            if (!s->mapped || !s->wl) continue;
            if (static_cast<int>(s->wl->current.layer) == layer &&
                s->wl->current.keyboard_interactive ==
                    ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_EXCLUSIVE) {
                return s->wl->surface;
            }
        }
    }
    return nullptr;
}

} // namespace lightwm::comp
