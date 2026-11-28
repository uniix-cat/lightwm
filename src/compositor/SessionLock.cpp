#include "compositor/SessionLock.hpp"

#include <algorithm>

namespace lightwm::comp {

SessionLockController::~SessionLockController() {
    shutdown();
}

void SessionLockController::shutdown() {
    m_newLockListener.detach();
    m_newSurfaceListener.detach();
    m_unlockListener.detach();
    m_lockDestroyListener.detach();

    for (auto& s : m_surfaces) {
        s->mapListener.detach();
        s->commitListener.detach();
        s->surfaceDestroyListener.detach();
        s->sceneDestroyListener.detach();
        s->destroyListener.detach();
        if (s->sceneTree) {
            wlr_scene_node_destroy(&s->sceneTree->node);
            s->sceneTree = nullptr;
        }
    }
    m_surfaces.clear();
    m_activeLock = nullptr;
    m_locked = false;
    m_mgr = nullptr;
}

bool SessionLockController::init(
    wl_display* display,
    wlr_scene_tree* lockLayer,
    OutputBoxFn getFullBox,
    FocusFn onFocusSurface,
    LockStateFn onLockState,
    ScheduleFrameFn onScheduleFrame) {
    m_lockLayer = lockLayer;
    m_getFullBox = std::move(getFullBox);
    m_onFocusSurface = std::move(onFocusSurface);
    m_onLockState = std::move(onLockState);
    m_onScheduleFrame = std::move(onScheduleFrame);

    m_mgr = wlr_session_lock_manager_v1_create(display);
    if (!m_mgr) return false;

    m_newLockListener.attach(&m_mgr->events.new_lock, [this](void* data) {
        onNewLock(static_cast<wlr_session_lock_v1*>(data));
    });
    return true;
}

void SessionLockController::onNewLock(wlr_session_lock_v1* lock) {
    if (!lock) return;
    if (m_activeLock) {
        wlr_session_lock_v1_destroy(lock);
        return;
    }

    m_activeLock = lock;
    m_locked = true;
    if (m_lockLayer) {
        wlr_scene_node_set_enabled(&m_lockLayer->node, true);
    }

    m_newSurfaceListener.attach(&lock->events.new_surface, [this](void* data) {
        onNewLockSurface(static_cast<wlr_session_lock_surface_v1*>(data));
    });
    m_unlockListener.attach(&lock->events.unlock, [this](void*) {
        clearActiveLock(true);
    });
    m_lockDestroyListener.attach(&lock->events.destroy, [this](void*) {
        clearActiveLock(false);
    });

    if (m_onLockState) m_onLockState(true);
    wlr_session_lock_v1_send_locked(lock);
    if (m_onScheduleFrame) m_onScheduleFrame(nullptr);
}

void SessionLockController::onNewLockSurface(wlr_session_lock_surface_v1* lockSurface) {
    if (!lockSurface || !lockSurface->surface || !m_lockLayer) return;

    auto item = std::make_unique<LockSurfaceView>();
    item->lockSurface = lockSurface;
    item->sceneTree = wlr_scene_subsurface_tree_create(m_lockLayer, lockSurface->surface);
    if (!item->sceneTree) return;

    LockSurfaceView* raw = item.get();
    raw->sceneDestroyListener.attach(&raw->sceneTree->node.events.destroy, [raw](void*) {
        raw->sceneDestroyListener.detach();
        raw->sceneTree = nullptr;
    });
    if (lockSurface->output && m_getFullBox) {
        const wlr_box box = m_getFullBox(lockSurface->output);
        if (box.width > 0 && box.height > 0) {
            wlr_scene_node_set_position(&raw->sceneTree->node, box.x, box.y);
            wlr_session_lock_surface_v1_configure(
                lockSurface, static_cast<uint32_t>(box.width), static_cast<uint32_t>(box.height));
        }
    }

    raw->mapListener.attach(&lockSurface->surface->events.map, [this, raw](void*) {
        raw->mapped = true;
        if (m_onFocusSurface && raw->lockSurface && raw->lockSurface->surface) {
            m_onFocusSurface(raw->lockSurface->surface);
        }
        if (m_onScheduleFrame) {
            m_onScheduleFrame(raw->lockSurface ? raw->lockSurface->output : nullptr);
        }
    });

    raw->commitListener.attach(&lockSurface->surface->events.commit, [this, raw](void*) {
        if (m_onScheduleFrame) {
            m_onScheduleFrame(raw->lockSurface ? raw->lockSurface->output : nullptr);
        }
    });

    raw->surfaceDestroyListener.attach(&lockSurface->surface->events.destroy, [raw](void*) {
        raw->mapListener.detach();
        raw->commitListener.detach();
        raw->surfaceDestroyListener.detach();
    });

    raw->destroyListener.attach(&lockSurface->events.destroy, [this, raw](void*) {
        raw->mapListener.detach();
        raw->commitListener.detach();
        raw->surfaceDestroyListener.detach();
        raw->sceneDestroyListener.detach();
        raw->destroyListener.detach();
        if (raw->sceneTree) {
            wlr_scene_node_destroy(&raw->sceneTree->node);
            raw->sceneTree = nullptr;
        }
        m_surfaces.erase(
            std::remove_if(m_surfaces.begin(), m_surfaces.end(),
                           [raw](const auto& p) { return p.get() == raw; }),
            m_surfaces.end());
        if (m_locked && m_onFocusSurface) {
            m_onFocusSurface(firstMappedSurface());
        }
    });

    m_surfaces.push_back(std::move(item));
}

void SessionLockController::clearActiveLock(bool unlockedGracefully) {
    m_newSurfaceListener.detach();
    m_unlockListener.detach();
    m_lockDestroyListener.detach();
    m_activeLock = nullptr;

    if (!unlockedGracefully) {
        // Keep session locked visually even if lock client crashed; only unlock when client sends unlock.
        // Note: if client vanished and was killed cleanly via unlock(), unlockedGracefully is true.
        if (m_lockLayer) wlr_scene_node_set_enabled(&m_lockLayer->node, true);
        if (m_onScheduleFrame) m_onScheduleFrame(nullptr);
        return;
    }

    m_locked = false;
    if (m_lockLayer) {
        wlr_scene_node_set_enabled(&m_lockLayer->node, false);
    }
    if (m_onLockState) m_onLockState(false);
    if (m_onScheduleFrame) m_onScheduleFrame(nullptr);
}

wlr_surface* SessionLockController::firstMappedSurface() const {
    for (const auto& s : m_surfaces) {
        if (s->mapped && s->lockSurface && s->lockSurface->surface) {
            return s->lockSurface->surface;
        }
    }
    return nullptr;
}

wlr_surface* SessionLockController::surfaceAt(double lx, double ly, double* outSx, double* outSy) const {
    if (!m_locked || !m_lockLayer) return nullptr;
    wlr_scene_node* node = wlr_scene_node_at(&m_lockLayer->node, lx, ly, outSx, outSy);
    if (!node || node->type != WLR_SCENE_NODE_BUFFER) return nullptr;
    wlr_scene_buffer* sb = wlr_scene_buffer_from_node(node);
    wlr_scene_surface* ss = wlr_scene_surface_try_from_buffer(sb);
    return ss ? ss->surface : nullptr;
}

void SessionLockController::reconfigureOutputs() {
    if (!m_getFullBox) return;
    for (const auto& s : m_surfaces) {
        if (!s->lockSurface || !s->lockSurface->output) continue;
        const wlr_box box = m_getFullBox(s->lockSurface->output);
        if (box.width <= 0 || box.height <= 0) continue;
        if (s->sceneTree) {
            wlr_scene_node_set_position(&s->sceneTree->node, box.x, box.y);
        }
        wlr_session_lock_surface_v1_configure(
            s->lockSurface, static_cast<uint32_t>(box.width), static_cast<uint32_t>(box.height));
    }
}

} // namespace lightwm::comp
