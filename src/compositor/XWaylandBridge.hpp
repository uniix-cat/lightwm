#pragma once

#include "compositor/WlrCompat.hpp"

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace lightwm::comp {

struct XWaylandUnmanagedView {
    wlr_xwayland_surface* xsurface = nullptr;
    wlr_scene_tree* sceneTree = nullptr;
    bool mapped = false;

    WlrListener associateListener;
    WlrListener dissociateListener;
    WlrListener sceneDestroyListener;
    WlrListener mapListener;
    WlrListener unmapListener;
    WlrListener requestConfigureListener;
    WlrListener setGeometryListener;
    WlrListener destroyListener;
};

// Hosts lazy wlr_xwayland bridge, forwarding managed X11 windows to WorkspaceManager
// and rendering unmanaged override-redirect popups/menus cleanly.
class XWaylandBridge {
public:
    using AddManagedFn = std::function<void(wlr_xwayland_surface*)>;
    using FocusOverrideFn = std::function<void(wlr_surface*)>;
    using ScheduleFrameFn = std::function<void()>;

    XWaylandBridge() = default;
    ~XWaylandBridge();
    void shutdown();

    bool init(
        wl_display* display,
        wlr_compositor* compositor,
        wlr_seat* seat,
        wlr_scene_tree* unmanagedLayer,
        AddManagedFn onManagedSurface,
        FocusOverrideFn onFocusOverride,
        ScheduleFrameFn onScheduleFrame);

    std::string displayName() const;
    wlr_xwayland* raw() const { return m_xwayland; }

private:
    void onReady();
    void onNewSurface(wlr_xwayland_surface* xsurface);
    void addUnmanagedSurface(wlr_xwayland_surface* xsurface);

    wlr_xwayland* m_xwayland = nullptr;
    wlr_seat* m_seat = nullptr;
    wlr_scene_tree* m_unmanagedLayer = nullptr;
    AddManagedFn m_onManagedSurface;
    FocusOverrideFn m_onFocusOverride;
    ScheduleFrameFn m_onScheduleFrame;

    WlrListener m_readyListener;
    WlrListener m_newSurfaceListener;
    std::vector<std::unique_ptr<XWaylandUnmanagedView>> m_unmanaged;
};

} // namespace lightwm::comp
