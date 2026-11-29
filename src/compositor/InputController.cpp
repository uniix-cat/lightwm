#include "compositor/InputController.hpp"
#include "compositor/Server.hpp"

#include <linux/input-event-codes.h>
#include <algorithm>
#include <cstring>
#include <ctime>
#include <string>

namespace lightwm::comp {

namespace {

uint32_t parseModMask(const QString& modsStr) {
    uint32_t mask = 0;
    for (const QString& part : modsStr.split(QLatin1Char('+'), Qt::SkipEmptyParts)) {
        const QString p = part.trimmed().toLower();
        if (p == QStringLiteral("super") || p == QStringLiteral("logo") || p == QStringLiteral("mod4")) {
            mask |= WLR_MODIFIER_LOGO;
        } else if (p == QStringLiteral("shift")) {
            mask |= WLR_MODIFIER_SHIFT;
        } else if (p == QStringLiteral("ctrl") || p == QStringLiteral("control")) {
            mask |= WLR_MODIFIER_CTRL;
        } else if (p == QStringLiteral("alt") || p == QStringLiteral("mod1")) {
            mask |= WLR_MODIFIER_ALT;
        }
    }
    return mask;
}

bool isTrackpointDevice(libinput_device* ldev) {
    if (!ldev) return false;
    if (udev_device* udev = libinput_device_get_udev_device(ldev)) {
        const char* prop = udev_device_get_property_value(udev, "ID_INPUT_POINTINGSTICK");
        const bool isStick = prop && std::strcmp(prop, "1") == 0;
        udev_device_unref(udev);
        if (isStick) return true;
    }
    const char* rawName = libinput_device_get_name(ldev);
    if (rawName) {
        const QString name = QString::fromUtf8(rawName).toLower();
        if (name.contains(QStringLiteral("trackpoint")) || name.contains(QStringLiteral("pointing stick"))) {
            return true;
        }
    }
    return false;
}

} // namespace

InputController::~InputController() {
    shutdown();
}

void InputController::shutdown() {
    m_newInputListener.detach();
    m_cursorMotionListener.detach();
    m_cursorMotionAbsListener.detach();
    m_cursorButtonListener.detach();
    m_cursorAxisListener.detach();
    m_cursorFrameListener.detach();
    m_swipeBeginListener.detach();
    m_swipeUpdateListener.detach();
    m_swipeEndListener.detach();
    m_pinchBeginListener.detach();
    m_pinchUpdateListener.detach();
    m_pinchEndListener.detach();
    m_holdBeginListener.detach();
    m_holdEndListener.detach();
    m_requestSetCursorListener.detach();
    m_requestSetSelectionListener.detach();
    m_keyboards.clear();
    m_pointers.clear();
    m_exclusiveSurface = nullptr;
    m_lastHoveredViewId = 0;
    m_pointerGestures = nullptr;
    m_wsSwipeActive = false;

    if (m_xcursorMgr) {
        wlr_xcursor_manager_destroy(m_xcursorMgr);
        m_xcursorMgr = nullptr;
    }
    if (m_cursor) {
        wlr_cursor_destroy(m_cursor);
        m_cursor = nullptr;
    }
    if (m_seat) {
        wlr_seat_destroy(m_seat);
        m_seat = nullptr;
    }
}

bool InputController::hasExclusiveFocus() const {
    return m_exclusiveSurface != nullptr || (m_server && m_server->sessionLock().isLocked());
}

bool InputController::init(
    Server* server,
    wl_display* display,
    wlr_backend* backend,
    wlr_output_layout* layout,
    const ConfigData& config) {
    m_server = server;
    m_config = config;

    m_seat = wlr_seat_create(display, "seat0");
    m_cursor = wlr_cursor_create();
    if (!m_seat || !m_cursor) return false;

    m_pointerGestures = wlr_pointer_gestures_v1_create(display);
    wlr_cursor_attach_output_layout(m_cursor, layout);

    const std::string cTheme = m_config.cursorTheme.toStdString();
    const uint32_t cSize = static_cast<uint32_t>(std::clamp(m_config.cursorSize, 12, 96));
    m_xcursorMgr = wlr_xcursor_manager_create(cTheme.empty() ? nullptr : cTheme.c_str(), cSize);
    if (!m_xcursorMgr) return false;

    m_newInputListener.attach(&backend->events.new_input, [this](void* data) {
        onNewInput(static_cast<wlr_input_device*>(data));
    });

    m_cursorMotionListener.attach(&m_cursor->events.motion, [this](void* data) {
        auto* ev = static_cast<wlr_pointer_motion_event*>(data);
        wlr_cursor_move(m_cursor, &ev->pointer->base, ev->delta_x, ev->delta_y);
        processCursorMotion(ev->time_msec);
    });

    m_cursorMotionAbsListener.attach(&m_cursor->events.motion_absolute, [this](void* data) {
        auto* ev = static_cast<wlr_pointer_motion_absolute_event*>(data);
        wlr_cursor_warp_absolute(m_cursor, &ev->pointer->base, ev->x, ev->y);
        processCursorMotion(ev->time_msec);
    });

    m_cursorButtonListener.attach(&m_cursor->events.button, [this](void* data) {
        auto* ev = static_cast<wlr_pointer_button_event*>(data);
        auto& ws = m_server->workspaces();
        if (ev->state == WL_POINTER_BUTTON_STATE_RELEASED) {
            if (ws.hasInteractiveOp()) {
                ws.endInteractiveOp();
                return;
            }
            wlr_seat_pointer_notify_button(m_seat, ev->time_msec, ev->button, ev->state);
            return;
        }

        if (m_server->sessionLock().isLocked()) {
            double sx = 0.0, sy = 0.0;
            if (wlr_surface* lockSurf = m_server->sessionLock().surfaceAt(m_cursor->x, m_cursor->y, &sx, &sy)) {
                focusSurface(lockSurf);
                wlr_seat_pointer_notify_button(m_seat, ev->time_msec, ev->button, ev->state);
            }
            return;
        }

        double sx = 0.0, sy = 0.0;
        bool layerAcceptsKb = false;
        if (wlr_surface* topSurf = m_server->layers().surfaceAt(
                m_cursor->x, m_cursor->y, true, &sx, &sy, &layerAcceptsKb)) {
            if (layerAcceptsKb) focusSurface(topSurf);
            wlr_seat_pointer_notify_button(m_seat, ev->time_msec, ev->button, ev->state);
            return;
        }

        wlr_keyboard* kb = wlr_seat_get_keyboard(m_seat);
        const uint32_t mods = kb ? wlr_keyboard_get_modifiers(kb) : 0;
        wlr_surface* winSurf = nullptr;
        ToplevelView* view = ws.toplevelAt(m_cursor->x, m_cursor->y, &winSurf, &sx, &sy);
        if (view && (mods & WLR_MODIFIER_LOGO)) {
            ws.focusToplevel(view, m_seat, hasExclusiveFocus());
            if (ev->button == BTN_LEFT) {
                ws.beginInteractiveMove(view, m_cursor->x, m_cursor->y);
                return;
            }
            if (ev->button == BTN_RIGHT) {
                ws.beginInteractiveResize(view, WLR_EDGE_BOTTOM | WLR_EDGE_RIGHT, m_cursor->x, m_cursor->y);
                return;
            }
        }
        if (view) {
            ws.focusToplevel(view, m_seat, hasExclusiveFocus());
        }
        wlr_seat_pointer_notify_button(m_seat, ev->time_msec, ev->button, ev->state);
    });

    m_cursorAxisListener.attach(&m_cursor->events.axis, [this](void* data) {
        auto* ev = static_cast<wlr_pointer_axis_event*>(data);
        wlr_seat_pointer_notify_axis(
            m_seat, ev->time_msec, ev->orientation, ev->delta, ev->delta_discrete, ev->source,
            ev->relative_direction);
    });

    m_cursorFrameListener.attach(&m_cursor->events.frame, [this](void*) {
        wlr_seat_pointer_notify_frame(m_seat);
    });

    // Touchpad gestures: 3-finger horizontal swipes animate workspace switching interactively;
    // all other gestures pass through to clients via zwp_pointer_gestures_v1.
    m_swipeBeginListener.attach(&m_cursor->events.swipe_begin, [this](void* data) {
        auto* ev = static_cast<wlr_pointer_swipe_begin_event*>(data);
        if (ev->fingers == 3 && !hasExclusiveFocus()) {
            m_wsSwipeActive = true;
            m_swipeDx = 0.0;
            m_swipeDy = 0.0;
            m_server->workspaces().beginSwipeGesture(m_cursor->x, m_cursor->y);
            return;
        }
        if (m_pointerGestures) {
            wlr_pointer_gestures_v1_send_swipe_begin(m_pointerGestures, m_seat, ev->time_msec, ev->fingers);
        }
    });

    m_swipeUpdateListener.attach(&m_cursor->events.swipe_update, [this](void* data) {
        auto* ev = static_cast<wlr_pointer_swipe_update_event*>(data);
        if (m_wsSwipeActive) {
            m_swipeDx += ev->dx;
            m_swipeDy += ev->dy;
            m_server->workspaces().updateSwipeGesture(m_swipeDx, m_swipeDy);
            return;
        }
        if (m_pointerGestures) {
            wlr_pointer_gestures_v1_send_swipe_update(m_pointerGestures, m_seat, ev->time_msec, ev->dx, ev->dy);
        }
    });

    m_swipeEndListener.attach(&m_cursor->events.swipe_end, [this](void* data) {
        auto* ev = static_cast<wlr_pointer_swipe_end_event*>(data);
        if (m_wsSwipeActive) {
            m_wsSwipeActive = false;
            m_server->workspaces().endSwipeGesture(ev->cancelled, m_seat, hasExclusiveFocus());
            m_swipeDx = 0.0;
            m_swipeDy = 0.0;
            return;
        }
        if (m_pointerGestures) {
            wlr_pointer_gestures_v1_send_swipe_end(m_pointerGestures, m_seat, ev->time_msec, ev->cancelled);
        }
    });

    m_pinchBeginListener.attach(&m_cursor->events.pinch_begin, [this](void* data) {
        if (!m_pointerGestures) return;
        auto* ev = static_cast<wlr_pointer_pinch_begin_event*>(data);
        wlr_pointer_gestures_v1_send_pinch_begin(m_pointerGestures, m_seat, ev->time_msec, ev->fingers);
    });
    m_pinchUpdateListener.attach(&m_cursor->events.pinch_update, [this](void* data) {
        if (!m_pointerGestures) return;
        auto* ev = static_cast<wlr_pointer_pinch_update_event*>(data);
        wlr_pointer_gestures_v1_send_pinch_update(
            m_pointerGestures, m_seat, ev->time_msec, ev->dx, ev->dy, ev->scale, ev->rotation);
    });
    m_pinchEndListener.attach(&m_cursor->events.pinch_end, [this](void* data) {
        if (!m_pointerGestures) return;
        auto* ev = static_cast<wlr_pointer_pinch_end_event*>(data);
        wlr_pointer_gestures_v1_send_pinch_end(m_pointerGestures, m_seat, ev->time_msec, ev->cancelled);
    });
    m_holdBeginListener.attach(&m_cursor->events.hold_begin, [this](void* data) {
        if (!m_pointerGestures) return;
        auto* ev = static_cast<wlr_pointer_hold_begin_event*>(data);
        wlr_pointer_gestures_v1_send_hold_begin(m_pointerGestures, m_seat, ev->time_msec, ev->fingers);
    });
    m_holdEndListener.attach(&m_cursor->events.hold_end, [this](void* data) {
        if (!m_pointerGestures) return;
        auto* ev = static_cast<wlr_pointer_hold_end_event*>(data);
        wlr_pointer_gestures_v1_send_hold_end(m_pointerGestures, m_seat, ev->time_msec, ev->cancelled);
    });

    m_requestSetCursorListener.attach(&m_seat->events.request_set_cursor, [this](void* data) {
        auto* ev = static_cast<wlr_seat_pointer_request_set_cursor_event*>(data);
        if (m_seat->pointer_state.focused_client == ev->seat_client) {
            wlr_cursor_set_surface(m_cursor, ev->surface, ev->hotspot_x, ev->hotspot_y);
        }
    });

    m_requestSetSelectionListener.attach(&m_seat->events.request_set_selection, [this](void* data) {
        auto* ev = static_cast<wlr_seat_request_set_selection_event*>(data);
        wlr_seat_set_selection(m_seat, ev->source, ev->serial);
    });

    return true;
}

void InputController::applyConfig(const ConfigData& config) {
    m_config = config;
    for (auto& kbd : m_keyboards) {
        applyKeyboardKeymap(kbd->wl);
    }
    for (auto& ptr : m_pointers) {
        applyLibinputConfig(ptr->dev);
    }
    const std::string cTheme = m_config.cursorTheme.toStdString();
    const uint32_t cSize = static_cast<uint32_t>(std::clamp(m_config.cursorSize, 12, 96));
    if (m_xcursorMgr) {
        wlr_xcursor_manager_destroy(m_xcursorMgr);
    }
    m_xcursorMgr = wlr_xcursor_manager_create(cTheme.empty() ? nullptr : cTheme.c_str(), cSize);
}

void InputController::focusSurface(wlr_surface* surface) {
    if (!m_seat || !surface) return;
    if (wlr_keyboard* kb = wlr_seat_get_keyboard(m_seat)) {
        wlr_seat_keyboard_notify_enter(m_seat, surface, kb->keycodes, kb->num_keycodes, &kb->modifiers);
    }
}

void InputController::setExclusiveLayerSurface(wlr_surface* surface) {
    if (m_exclusiveSurface == surface) return;
    m_exclusiveSurface = surface;
    if (m_server && m_server->sessionLock().isLocked()) return;
    if (m_exclusiveSurface) {
        focusSurface(m_exclusiveSurface);
    } else if (CompositorOutput* out = m_server->outputs().primaryOutput()) {
        m_server->workspaces().ensureValidFocus(out, m_seat, false);
    }
}

void InputController::onNewInput(wlr_input_device* dev) {
    switch (dev->type) {
    case WLR_INPUT_DEVICE_KEYBOARD:
        setupKeyboard(dev);
        break;
    case WLR_INPUT_DEVICE_POINTER:
        setupPointer(dev);
        break;
    default:
        break;
    }

    uint32_t caps = WL_SEAT_CAPABILITY_POINTER;
    if (!m_keyboards.empty()) caps |= WL_SEAT_CAPABILITY_KEYBOARD;
    wlr_seat_set_capabilities(m_seat, caps);
}

void InputController::applyLibinputConfig(wlr_input_device* dev) {
    if (!dev || !wlr_input_device_is_libinput(dev)) return;
    libinput_device* ldev = wlr_libinput_get_device_handle(dev);
    if (!ldev) return;

    if (isTrackpointDevice(ldev)) {
        if (libinput_device_config_scroll_has_natural_scroll(ldev)) {
            libinput_device_config_scroll_set_natural_scroll_enabled(
                ldev, m_config.trackpointNaturalScroll ? 1 : 0);
        }
        if (libinput_device_config_accel_is_available(ldev)) {
            libinput_device_config_accel_set_speed(
                ldev, std::clamp(m_config.trackpointSpeed, -1.0, 1.0));
            const uint32_t profiles = libinput_device_config_accel_get_profiles(ldev);
            const auto desired = (m_config.trackpointAccelProfile == QStringLiteral("flat"))
                ? LIBINPUT_CONFIG_ACCEL_PROFILE_FLAT
                : LIBINPUT_CONFIG_ACCEL_PROFILE_ADAPTIVE;
            if (profiles & desired) {
                libinput_device_config_accel_set_profile(ldev, desired);
            }
        }
        const uint32_t scrollMethods = libinput_device_config_scroll_get_methods(ldev);
        if (scrollMethods & LIBINPUT_CONFIG_SCROLL_ON_BUTTON_DOWN) {
            if (m_config.trackpointMiddleButtonScroll) {
                libinput_device_config_scroll_set_method(ldev, LIBINPUT_CONFIG_SCROLL_ON_BUTTON_DOWN);
                libinput_device_config_scroll_set_button(ldev, BTN_MIDDLE);
            } else {
                libinput_device_config_scroll_set_method(ldev, LIBINPUT_CONFIG_SCROLL_NO_SCROLL);
            }
        }
        return;
    }

    if (libinput_device_config_tap_get_finger_count(ldev) > 0) {
        libinput_device_config_tap_set_enabled(
            ldev, m_config.tapToClick ? LIBINPUT_CONFIG_TAP_ENABLED : LIBINPUT_CONFIG_TAP_DISABLED);
    }
    if (libinput_device_config_scroll_has_natural_scroll(ldev)) {
        libinput_device_config_scroll_set_natural_scroll_enabled(ldev, m_config.naturalScroll ? 1 : 0);
    }
    if (libinput_device_config_accel_is_available(ldev)) {
        libinput_device_config_accel_set_speed(ldev, std::clamp(m_config.pointerSpeed, -1.0, 1.0));
    }
}

void InputController::applyKeyboardKeymap(wlr_keyboard* kb) {
    if (!kb) return;
    xkb_context* ctx = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
    if (!ctx) return;

    const std::string layouts = m_config.keyboardLayouts.isEmpty()
                                    ? std::string("us")
                                    : m_config.keyboardLayouts.toStdString();
    const std::string options = m_config.keyboardOptions.toStdString();
    xkb_rule_names rules{
        .rules = nullptr,
        .model = nullptr,
        .layout = layouts.c_str(),
        .variant = nullptr,
        .options = options.empty() ? nullptr : options.c_str(),
    };
    if (xkb_keymap* keymap = xkb_keymap_new_from_names(ctx, &rules, XKB_KEYMAP_COMPILE_NO_FLAGS)) {
        wlr_keyboard_set_keymap(kb, keymap);
        xkb_keymap_unref(keymap);
        refreshKeyboardLayoutName(kb);
    }
    xkb_context_unref(ctx);
}

void InputController::refreshKeyboardLayoutName(wlr_keyboard* kb) {
    if (!kb || !kb->keymap) return;
    const char* name = xkb_keymap_layout_get_name(kb->keymap, kb->modifiers.group);
    const QString next = name ? QString::fromUtf8(name) : QStringLiteral("us");
    if (m_keyboardLayout != next) {
        m_keyboardLayout = next;
        m_server->broadcastIpcState();
    }
}

void InputController::setupKeyboard(wlr_input_device* dev) {
    wlr_keyboard* kb = wlr_keyboard_from_input_device(dev);
    applyKeyboardKeymap(kb);
    wlr_keyboard_set_repeat_info(kb, 25, 400);

    auto entry = std::make_unique<KeyboardDevice>();
    entry->wl = kb;
    KeyboardDevice* raw = entry.get();

    entry->modifiersListener.attach(&kb->events.modifiers, [this, kb](void*) {
        wlr_seat_set_keyboard(m_seat, kb);
        wlr_seat_keyboard_notify_modifiers(m_seat, &kb->modifiers);
        refreshKeyboardLayoutName(kb);
    });

    entry->keyListener.attach(&kb->events.key, [this, kb](void* data) {
        auto* ev = static_cast<wlr_keyboard_key_event*>(data);
        wlr_seat_set_keyboard(m_seat, kb);

        bool handled = false;
        if (!m_server->sessionLock().isLocked() &&
            ev->state == WL_KEYBOARD_KEY_STATE_PRESSED && kb->xkb_state) {
            const xkb_keycode_t keycode = ev->keycode + 8;
            const xkb_keysym_t* syms = nullptr;
            const int nsyms = xkb_state_key_get_syms(kb->xkb_state, keycode, &syms);
            const uint32_t mods = wlr_keyboard_get_modifiers(kb) &
                                  (WLR_MODIFIER_LOGO | WLR_MODIFIER_SHIFT | WLR_MODIFIER_CTRL | WLR_MODIFIER_ALT);
            for (int i = 0; i < nsyms; ++i) {
                if (handleShortcut(mods, syms[i])) {
                    handled = true;
                    break;
                }
            }
        }

        if (!handled) {
            wlr_seat_keyboard_notify_key(m_seat, ev->time_msec, ev->keycode, ev->state);
        }
    });

    entry->destroyListener.attach(&dev->events.destroy, [this, raw](void*) {
        raw->modifiersListener.detach();
        raw->keyListener.detach();
        raw->destroyListener.detach();
        m_keyboards.erase(
            std::remove_if(m_keyboards.begin(), m_keyboards.end(),
                           [raw](const auto& ptr) { return ptr.get() == raw; }),
            m_keyboards.end());
    });

    wlr_seat_set_keyboard(m_seat, kb);
    m_keyboards.push_back(std::move(entry));
}

void InputController::setupPointer(wlr_input_device* dev) {
    wlr_cursor_attach_input_device(m_cursor, dev);
    applyLibinputConfig(dev);

    auto ptr = std::make_unique<PointerDevice>();
    ptr->dev = dev;
    PointerDevice* raw = ptr.get();
    ptr->destroyListener.attach(&dev->events.destroy, [this, raw](void*) {
        raw->destroyListener.detach();
        m_pointers.erase(
            std::remove_if(m_pointers.begin(), m_pointers.end(),
                           [raw](const auto& p) { return p.get() == raw; }),
            m_pointers.end());
    });
    m_pointers.push_back(std::move(ptr));
}

bool InputController::dispatchAction(const QString& action, const QString& command) {
    auto& ws = m_server->workspaces();
    auto switchFocusWithWarp = [&](auto&& fn) {
        ToplevelView* prev = ws.focused();
        fn();
        if (ws.focused() && ws.focused() != prev) {
            warpCursorToFocused();
        }
    };

    if (action == QStringLiteral("spawn_terminal")) {
        m_server->spawnTerminal();
    } else if (action == QStringLiteral("close_focused")) {
        ws.closeFocused();
    } else if (action == QStringLiteral("toggle_float")) {
        ws.toggleFloatFocused(m_seat);
    } else if (action == QStringLiteral("toggle_fullscreen")) {
        ws.toggleFullscreenFocused();
    } else if (action == QStringLiteral("focus_left")) {
        switchFocusWithWarp([&]() { ws.focusDirection(FocusDirection::Left, m_seat); });
    } else if (action == QStringLiteral("focus_down")) {
        switchFocusWithWarp([&]() { ws.focusDirection(FocusDirection::Down, m_seat); });
    } else if (action == QStringLiteral("focus_up")) {
        switchFocusWithWarp([&]() { ws.focusDirection(FocusDirection::Up, m_seat); });
    } else if (action == QStringLiteral("focus_right")) {
        switchFocusWithWarp([&]() { ws.focusDirection(FocusDirection::Right, m_seat); });
    } else if (action == QStringLiteral("cycle_focus")) {
        switchFocusWithWarp([&]() { ws.cycleFocus(m_seat, false); });
    } else if (action == QStringLiteral("cycle_focus_prev")) {
        switchFocusWithWarp([&]() { ws.cycleFocus(m_seat, true); });
    } else if (action == QStringLiteral("toggle_launcher")) {
        m_server->emitShellEvent(QStringLiteral("toggle_launcher"));
    } else if (action == QStringLiteral("lock_screen")) {
        m_server->emitShellEvent(QStringLiteral("lock_screen"));
    } else if (action == QStringLiteral("screenshot")) {
        m_server->emitShellEvent(QStringLiteral("screenshot"));
    } else if (action == QStringLiteral("audio_raise")) {
        m_server->emitShellEvent(QStringLiteral("audio_step"), 5);
    } else if (action == QStringLiteral("audio_lower")) {
        m_server->emitShellEvent(QStringLiteral("audio_step"), -5);
    } else if (action == QStringLiteral("audio_mute")) {
        m_server->emitShellEvent(QStringLiteral("audio_mute_toggle"));
    } else if (action == QStringLiteral("brightness_up")) {
        m_server->emitShellEvent(QStringLiteral("brightness_step"), 5);
    } else if (action == QStringLiteral("brightness_down")) {
        m_server->emitShellEvent(QStringLiteral("brightness_step"), -5);
    } else if (action == QStringLiteral("custom")) {
        m_server->spawnCommand(command.toStdString());
    } else {
        return false;
    }
    return true;
}

bool InputController::handleShortcut(uint32_t mods, xkb_keysym_t sym) {
    xkb_keysym_t lower = xkb_keysym_to_lower(sym);
    if (lower == XKB_KEY_ISO_Left_Tab) lower = XKB_KEY_Tab;

    if (mods == (WLR_MODIFIER_LOGO | WLR_MODIFIER_SHIFT) && lower == XKB_KEY_q) {
        m_server->quit();
        return true;
    }

    if (mods == WLR_MODIFIER_LOGO && lower >= XKB_KEY_1 && lower <= XKB_KEY_9) {
        const int target = static_cast<int>(lower - XKB_KEY_0);
        m_server->workspaces().switchWorkspace(target, m_seat, hasExclusiveFocus());
        return true;
    }
    if (mods == (WLR_MODIFIER_LOGO | WLR_MODIFIER_SHIFT) && lower >= XKB_KEY_1 && lower <= XKB_KEY_9) {
        const int target = static_cast<int>(lower - XKB_KEY_0);
        m_server->workspaces().moveFocusedToWorkspace(target, m_seat, hasExclusiveFocus());
        return true;
    }

    for (const ShortcutEntry& sc : m_config.shortcuts) {
        const uint32_t scMods = parseModMask(sc.mods);
        xkb_keysym_t scSym = xkb_keysym_to_lower(
            xkb_keysym_from_name(sc.key.toUtf8().constData(), XKB_KEYSYM_CASE_INSENSITIVE));
        if (scSym == XKB_KEY_ISO_Left_Tab) scSym = XKB_KEY_Tab;
        if (scSym != XKB_KEY_NoSymbol && mods == scMods && lower == scSym) {
            if (dispatchAction(sc.action, sc.command)) return true;
        }
    }

    if (mods == WLR_MODIFIER_LOGO && lower == XKB_KEY_Return) {
        m_server->spawnTerminal();
        return true;
    }
    return false;
}

void InputController::processCursorMotion(uint32_t timeMsec, bool allowFocusFollow) {
    if (m_server->sessionLock().isLocked()) {
        double sx = 0.0, sy = 0.0;
        wlr_surface* lockSurf = m_server->sessionLock().surfaceAt(m_cursor->x, m_cursor->y, &sx, &sy);
        if (!lockSurf) {
            wlr_cursor_set_xcursor(m_cursor, m_xcursorMgr, "default");
            wlr_seat_pointer_notify_clear_focus(m_seat);
            return;
        }
        wlr_seat_pointer_notify_enter(m_seat, lockSurf, sx, sy);
        wlr_seat_pointer_notify_motion(m_seat, timeMsec, sx, sy);
        return;
    }

    auto& ws = m_server->workspaces();
    if (ws.hasInteractiveOp()) {
        ws.updateInteractiveOp(m_cursor->x, m_cursor->y);
        return;
    }

    double sx = 0.0, sy = 0.0;
    wlr_surface* surf = m_server->layers().surfaceAt(m_cursor->x, m_cursor->y, true, &sx, &sy, nullptr);
    ToplevelView* hoveredView = nullptr;
    if (!surf) {
        hoveredView = ws.toplevelAt(m_cursor->x, m_cursor->y, &surf, &sx, &sy);
    }
    if (!surf) {
        surf = m_server->layers().surfaceAt(m_cursor->x, m_cursor->y, false, &sx, &sy, nullptr);
    }

    const uint64_t hoveredId = hoveredView ? hoveredView->id : 0;
    if (allowFocusFollow && m_config.focusFollowsMouse && !hasExclusiveFocus() &&
        hoveredView && hoveredId != m_lastHoveredViewId && hoveredView != ws.focused()) {
        ws.focusToplevel(hoveredView, m_seat, false);
    }
    m_lastHoveredViewId = hoveredId;

    if (!surf) {
        wlr_cursor_set_xcursor(m_cursor, m_xcursorMgr, "default");
        wlr_seat_pointer_notify_clear_focus(m_seat);
        return;
    }
    wlr_seat_pointer_notify_enter(m_seat, surf, sx, sy);
    wlr_seat_pointer_notify_motion(m_seat, timeMsec, sx, sy);
}

void InputController::refreshPointerFocus() {
    if (!m_cursor || !m_seat) return;
    timespec now{};
    clock_gettime(CLOCK_MONOTONIC, &now);
    const uint32_t msec = static_cast<uint32_t>(now.tv_sec * 1000 + now.tv_nsec / 1000000);
    processCursorMotion(msec, false);
}

void InputController::warpCursorToFocused() {
    if (!m_config.cursorFollowsFocus || !m_cursor || !m_server || hasExclusiveFocus()) return;
    ToplevelView* view = m_server->workspaces().focused();
    if (!view || !view->mapped) return;
    CompositorOutput* out = m_server->outputs().findByWlr(view->output);
    if (!out || view->workspace != out->activeWorkspace) return;
    const Rect r = m_server->workspaces().viewRect(view, out);
    if (r.width <= 0 || r.height <= 0) return;

    const double cx = r.x + r.width * 0.5;
    const double cy = r.y + r.height * 0.5;
    wlr_cursor_warp_closest(m_cursor, nullptr, cx, cy);
    m_lastHoveredViewId = view->id;
    refreshPointerFocus();
}

} // namespace lightwm::comp
