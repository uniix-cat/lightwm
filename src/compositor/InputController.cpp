#include "compositor/InputController.hpp"
#include "compositor/Server.hpp"

#include <linux/input-event-codes.h>
#include <algorithm>
#include <cstdlib>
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
    m_requestSetCursorListener.detach();
    m_requestSetSelectionListener.detach();
    m_keyboards.clear();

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
        if (ev->state == WL_POINTER_BUTTON_STATE_RELEASED) {
            if (m_server->hasInteractiveOp()) {
                m_server->endInteractiveOp();
                return;
            }
            wlr_seat_pointer_notify_button(m_seat, ev->time_msec, ev->button, ev->state);
            return;
        }

        // Check Super+LMB / Super+RMB window drag/resize
        wlr_keyboard* kb = wlr_seat_get_keyboard(m_seat);
        const uint32_t mods = kb ? wlr_keyboard_get_modifiers(kb) : 0;
        double sx = 0.0, sy = 0.0;
        wlr_surface* surf = nullptr;
        ToplevelView* view = m_server->toplevelAt(m_cursor->x, m_cursor->y, &surf, &sx, &sy);
        if (view && (mods & WLR_MODIFIER_LOGO)) {
            m_server->focusToplevel(view);
            if (ev->button == BTN_LEFT) {
                m_server->beginInteractiveMove(view);
                return;
            }
            if (ev->button == BTN_RIGHT) {
                m_server->beginInteractiveResize(view, WLR_EDGE_BOTTOM | WLR_EDGE_RIGHT);
                return;
            }
        }

        if (view) {
            m_server->focusToplevel(view);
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
    if (!m_keyboards.empty()) {
        caps |= WL_SEAT_CAPABILITY_KEYBOARD;
    }
    wlr_seat_set_capabilities(m_seat, caps);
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
    }
    xkb_context_unref(ctx);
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
    });

    entry->keyListener.attach(&kb->events.key, [this, kb](void* data) {
        auto* ev = static_cast<wlr_keyboard_key_event*>(data);
        wlr_seat_set_keyboard(m_seat, kb);

        bool handled = false;
        if (ev->state == WL_KEYBOARD_KEY_STATE_PRESSED && kb->xkb_state) {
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
}

bool InputController::handleShortcut(uint32_t mods, xkb_keysym_t sym) {
    const xkb_keysym_t lower = xkb_keysym_to_lower(sym);

    // Emergency nested exit hotkey
    if (mods == (WLR_MODIFIER_LOGO | WLR_MODIFIER_SHIFT) && lower == XKB_KEY_q) {
        m_server->quit();
        return true;
    }

    // Fallback Stage 1 terminal & close bindings + user-configured shortcuts
    for (const ShortcutEntry& sc : m_config.shortcuts) {
        const uint32_t scMods = parseModMask(sc.mods);
        const xkb_keysym_t scSym = xkb_keysym_to_lower(
            xkb_keysym_from_name(sc.key.toUtf8().constData(), XKB_KEYSYM_CASE_INSENSITIVE));
        if (scSym != XKB_KEY_NoSymbol && mods == scMods && lower == scSym) {
            if (sc.action == QStringLiteral("spawn_terminal")) {
                m_server->spawnTerminal();
                return true;
            }
            if (sc.action == QStringLiteral("close_focused")) {
                m_server->closeFocusedToplevel();
                return true;
            }
        }
    }

    if (mods == WLR_MODIFIER_LOGO && (lower == XKB_KEY_Return || lower == XKB_KEY_q)) {
        m_server->spawnTerminal();
        return true;
    }
    if (mods == WLR_MODIFIER_LOGO && lower == XKB_KEY_c) {
        m_server->closeFocusedToplevel();
        return true;
    }
    if (mods == WLR_MODIFIER_LOGO && lower == XKB_KEY_Tab) {
        m_server->cycleFocus();
        return true;
    }
    return false;
}

void InputController::processCursorMotion(uint32_t timeMsec) {
    if (m_server->hasInteractiveOp()) {
        m_server->updateInteractiveOp(m_cursor->x, m_cursor->y);
        return;
    }

    double sx = 0.0, sy = 0.0;
    wlr_surface* surf = nullptr;
    ToplevelView* view = m_server->toplevelAt(m_cursor->x, m_cursor->y, &surf, &sx, &sy);
    if (!view) {
        wlr_cursor_set_xcursor(m_cursor, m_xcursorMgr, "default");
    }
    if (surf) {
        wlr_seat_pointer_notify_enter(m_seat, surf, sx, sy);
        wlr_seat_pointer_notify_motion(m_seat, timeMsec, sx, sy);
    } else {
        wlr_seat_pointer_notify_clear_focus(m_seat);
    }
}

} // namespace lightwm::comp
