#include "compositor/XWaylandBridge.hpp"

#include <algorithm>
#include <cstdlib>

namespace lightwm::comp {

XWaylandBridge::~XWaylandBridge() {
    shutdown();
}

void XWaylandBridge::shutdown() {
    m_readyListener.detach();
    m_newSurfaceListener.detach();

    for (auto& u : m_unmanaged) {
        u->associateListener.detach();
        u->dissociateListener.detach();
        u->sceneDestroyListener.detach();
        u->mapListener.detach();
        u->unmapListener.detach();
        u->requestConfigureListener.detach();
        u->setGeometryListener.detach();
        u->destroyListener.detach();
        if (u->sceneTree) {
            wlr_scene_node_destroy(&u->sceneTree->node);
            u->sceneTree = nullptr;
        }
    }
    m_unmanaged.clear();

    if (m_xwayland) {
        wlr_xwayland_destroy(m_xwayland);
        m_xwayland = nullptr;
    }
}

bool XWaylandBridge::init(
    wl_display* display,
    wlr_compositor* compositor,
    wlr_seat* seat,
    wlr_scene_tree* unmanagedLayer,
    AddManagedFn onManagedSurface,
    FocusOverrideFn onFocusOverride,
    ScheduleFrameFn onScheduleFrame) {
    m_seat = seat;
    m_unmanagedLayer = unmanagedLayer;
    m_onManagedSurface = std::move(onManagedSurface);
    m_onFocusOverride = std::move(onFocusOverride);
    m_onScheduleFrame = std::move(onScheduleFrame);

    m_xwayland = wlr_xwayland_create(display, compositor, true);
    if (!m_xwayland) {
        wlr_log(WLR_INFO, "XWayland unavailable (disabled or Xwayland binary missing)");
        return false;
    }

    if (m_xwayland->display_name && m_xwayland->display_name[0] != '\0') {
        ::setenv("DISPLAY", m_xwayland->display_name, 1);
    }

    m_readyListener.attach(&m_xwayland->events.ready, [this](void*) { onReady(); });
    m_newSurfaceListener.attach(&m_xwayland->events.new_surface, [this](void* data) {
        onNewSurface(static_cast<wlr_xwayland_surface*>(data));
    });
    return true;
}

std::string XWaylandBridge::displayName() const {
    return (m_xwayland && m_xwayland->display_name) ? std::string(m_xwayland->display_name) : std::string();
}

void XWaylandBridge::onReady() {
    if (!m_xwayland) return;
    if (m_seat) {
        wlr_xwayland_set_seat(m_xwayland, m_seat);
    }
    if (m_xwayland->display_name && m_xwayland->display_name[0] != '\0') {
        ::setenv("DISPLAY", m_xwayland->display_name, 1);
        wlr_log(WLR_INFO, "XWayland ready on DISPLAY=%s", m_xwayland->display_name);
    }
}

void XWaylandBridge::onNewSurface(wlr_xwayland_surface* xsurface) {
    if (!xsurface) return;
    if (xsurface->override_redirect) {
        addUnmanagedSurface(xsurface);
        return;
    }
    if (m_onManagedSurface) {
        m_onManagedSurface(xsurface);
    }
}

void XWaylandBridge::addUnmanagedSurface(wlr_xwayland_surface* xsurface) {
    auto item = std::make_unique<XWaylandUnmanagedView>();
    item->xsurface = xsurface;
    XWaylandUnmanagedView* raw = item.get();

    raw->associateListener.attach(&xsurface->events.associate, [this, raw](void*) {
        if (!raw->xsurface || !raw->xsurface->surface || !m_unmanagedLayer) return;
        raw->sceneTree = wlr_scene_subsurface_tree_create(m_unmanagedLayer, raw->xsurface->surface);
        if (raw->sceneTree) {
            raw->sceneDestroyListener.attach(&raw->sceneTree->node.events.destroy, [raw](void*) {
                raw->sceneDestroyListener.detach();
                raw->sceneTree = nullptr;
            });
            wlr_scene_node_set_position(&raw->sceneTree->node, raw->xsurface->x, raw->xsurface->y);
        }
        raw->mapListener.attach(&raw->xsurface->surface->events.map, [this, raw](void*) {
            raw->mapped = true;
            if (raw->sceneTree) {
                wlr_scene_node_set_position(&raw->sceneTree->node, raw->xsurface->x, raw->xsurface->y);
                wlr_scene_node_set_enabled(&raw->sceneTree->node, true);
            }
            if (raw->xsurface && wlr_xwayland_surface_override_redirect_wants_focus(raw->xsurface) &&
                m_onFocusOverride) {
                m_onFocusOverride(raw->xsurface->surface);
            }
            if (m_onScheduleFrame) m_onScheduleFrame();
        });
        raw->unmapListener.attach(&raw->xsurface->surface->events.unmap, [this, raw](void*) {
            raw->mapped = false;
            if (raw->sceneTree) {
                wlr_scene_node_set_enabled(&raw->sceneTree->node, false);
            }
            if (m_onScheduleFrame) m_onScheduleFrame();
        });
    });

    raw->dissociateListener.attach(&xsurface->events.dissociate, [this, raw](void*) {
        raw->mapListener.detach();
        raw->unmapListener.detach();
        raw->sceneDestroyListener.detach();
        raw->mapped = false;
        if (raw->sceneTree) {
            wlr_scene_node_destroy(&raw->sceneTree->node);
            raw->sceneTree = nullptr;
        }
        if (m_onScheduleFrame) m_onScheduleFrame();
    });

    raw->requestConfigureListener.attach(&xsurface->events.request_configure, [raw](void* data) {
        auto* ev = static_cast<wlr_xwayland_surface_configure_event*>(data);
        if (raw->xsurface) {
            wlr_xwayland_surface_configure(raw->xsurface, ev->x, ev->y, ev->width, ev->height);
        }
    });

    raw->setGeometryListener.attach(&xsurface->events.set_geometry, [this, raw](void*) {
        if (raw->sceneTree && raw->xsurface) {
            wlr_scene_node_set_position(&raw->sceneTree->node, raw->xsurface->x, raw->xsurface->y);
        }
        if (m_onScheduleFrame) m_onScheduleFrame();
    });

    raw->destroyListener.attach(&xsurface->events.destroy, [this, raw](void*) {
        raw->associateListener.detach();
        raw->dissociateListener.detach();
        raw->sceneDestroyListener.detach();
        raw->mapListener.detach();
        raw->unmapListener.detach();
        raw->requestConfigureListener.detach();
        raw->setGeometryListener.detach();
        raw->destroyListener.detach();
        if (raw->sceneTree) {
            wlr_scene_node_destroy(&raw->sceneTree->node);
            raw->sceneTree = nullptr;
        }
        m_unmanaged.erase(
            std::remove_if(m_unmanaged.begin(), m_unmanaged.end(),
                           [raw](const auto& p) { return p.get() == raw; }),
            m_unmanaged.end());
    });

    m_unmanaged.push_back(std::move(item));
}

} // namespace lightwm::comp
