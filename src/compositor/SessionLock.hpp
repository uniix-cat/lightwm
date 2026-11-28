#pragma once

#include "compositor/WlrCompat.hpp"

#include <functional>
#include <memory>
#include <vector>

namespace lightwm::comp {

struct LockSurfaceView {
    wlr_session_lock_surface_v1* lockSurface = nullptr;
    wlr_scene_tree* sceneTree = nullptr;
    bool mapped = false;

    WlrListener mapListener;
    WlrListener commitListener;
    WlrListener surfaceDestroyListener;
    WlrListener sceneDestroyListener;
    WlrListener destroyListener;
};

// Implements ext-session-lock-v1 lock surfaces, rendering isolation, and focus capture.
class SessionLockController {
public:
    using OutputBoxFn = std::function<wlr_box(wlr_output*)>;
    using FocusFn = std::function<void(wlr_surface*)>;
    using LockStateFn = std::function<void(bool locked)>;
    using ScheduleFrameFn = std::function<void(wlr_output*)>;

    SessionLockController() = default;
    ~SessionLockController();
    void shutdown();

    bool init(
        wl_display* display,
        wlr_scene_tree* lockLayer,
        OutputBoxFn getFullBox,
        FocusFn onFocusSurface,
        LockStateFn onLockState,
        ScheduleFrameFn onScheduleFrame);

    bool isLocked() const { return m_locked; }
    wlr_surface* firstMappedSurface() const;
    wlr_surface* surfaceAt(double lx, double ly, double* outSx, double* outSy) const;
    void reconfigureOutputs();

private:
    void onNewLock(wlr_session_lock_v1* lock);
    void onNewLockSurface(wlr_session_lock_surface_v1* lockSurface);
    void clearActiveLock(bool unlockedGracefully);

    wlr_session_lock_manager_v1* m_mgr = nullptr;
    wlr_session_lock_v1* m_activeLock = nullptr;
    wlr_scene_tree* m_lockLayer = nullptr;
    bool m_locked = false;

    OutputBoxFn m_getFullBox;
    FocusFn m_onFocusSurface;
    LockStateFn m_onLockState;
    ScheduleFrameFn m_onScheduleFrame;

    WlrListener m_newLockListener;
    WlrListener m_newSurfaceListener;
    WlrListener m_unlockListener;
    WlrListener m_lockDestroyListener;

    std::vector<std::unique_ptr<LockSurfaceView>> m_surfaces;
};

} // namespace lightwm::comp
