#pragma once

#include "compositor/WlrCompat.hpp"
#include "core/Config.hpp"

#include <QString>
#include <cstdint>
#include <memory>
#include <vector>

namespace lightwm::comp {

class Server;

struct KeyboardDevice {
    wlr_keyboard* wl = nullptr;
    WlrListener modifiersListener;
    WlrListener keyListener;
    WlrListener destroyListener;
};

struct PointerDevice {
    wlr_input_device* dev = nullptr;
    WlrListener destroyListener;
};

// Manages wlroots seat, XKB layouts/shortcuts, libinput pointer config,
// 3-finger workspace swipe gestures, cursor routing, and session lock capture.
class InputController {
public:
    InputController() = default;
    ~InputController();
    void shutdown();

    bool init(
        Server* server,
        wl_display* display,
        wlr_backend* backend,
        wlr_output_layout* layout,
        const ConfigData& config);

    void applyConfig(const ConfigData& config);
    void setExclusiveLayerSurface(wlr_surface* surface);
    void focusSurface(wlr_surface* surface);
    void refreshPointerFocus();

    wlr_seat* seat() const { return m_seat; }
    wlr_cursor* cursor() const { return m_cursor; }
    double cursorX() const { return m_cursor ? m_cursor->x : 0.0; }
    double cursorY() const { return m_cursor ? m_cursor->y : 0.0; }
    const QString& keyboardLayout() const { return m_keyboardLayout; }
    bool hasExclusiveFocus() const;

private:
    void onNewInput(wlr_input_device* dev);
    void setupKeyboard(wlr_input_device* dev);
    void setupPointer(wlr_input_device* dev);
    void applyLibinputConfig(wlr_input_device* dev);
    void applyKeyboardKeymap(wlr_keyboard* kb);
    void refreshKeyboardLayoutName(wlr_keyboard* kb);

    bool handleShortcut(uint32_t mods, xkb_keysym_t sym);
    bool dispatchAction(const QString& action, const QString& command);
    void processCursorMotion(uint32_t timeMsec, bool allowFocusFollow = true);
    void warpCursorToFocused();

    Server* m_server = nullptr;
    wlr_seat* m_seat = nullptr;
    wlr_cursor* m_cursor = nullptr;
    wlr_xcursor_manager* m_xcursorMgr = nullptr;
    wlr_pointer_gestures_v1* m_pointerGestures = nullptr;
    ConfigData m_config;
    QString m_keyboardLayout = QStringLiteral("us");
    wlr_surface* m_exclusiveSurface = nullptr;
    uint64_t m_lastHoveredViewId = 0;

    bool m_wsSwipeActive = false;
    double m_swipeDx = 0.0;
    double m_swipeDy = 0.0;

    WlrListener m_newInputListener;
    WlrListener m_cursorMotionListener;
    WlrListener m_cursorMotionAbsListener;
    WlrListener m_cursorButtonListener;
    WlrListener m_cursorAxisListener;
    WlrListener m_cursorFrameListener;
    WlrListener m_swipeBeginListener;
    WlrListener m_swipeUpdateListener;
    WlrListener m_swipeEndListener;
    WlrListener m_pinchBeginListener;
    WlrListener m_pinchUpdateListener;
    WlrListener m_pinchEndListener;
    WlrListener m_holdBeginListener;
    WlrListener m_holdEndListener;
    WlrListener m_requestSetCursorListener;
    WlrListener m_requestSetSelectionListener;

    std::vector<std::unique_ptr<KeyboardDevice>> m_keyboards;
    std::vector<std::unique_ptr<PointerDevice>> m_pointers;
};

} // namespace lightwm::comp
