#pragma once

#include "compositor/WlrCompat.hpp"
#include "core/Config.hpp"

#include <QString>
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

// Manages wlroots seat, XKB layouts/shortcuts, pointer cursor & routing across layer/window trees.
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

    wlr_seat* seat() const { return m_seat; }
    wlr_cursor* cursor() const { return m_cursor; }
    double cursorX() const { return m_cursor ? m_cursor->x : 0.0; }
    double cursorY() const { return m_cursor ? m_cursor->y : 0.0; }
    const QString& keyboardLayout() const { return m_keyboardLayout; }
    bool hasExclusiveFocus() const { return m_exclusiveSurface != nullptr; }

private:
    void onNewInput(wlr_input_device* dev);
    void setupKeyboard(wlr_input_device* dev);
    void setupPointer(wlr_input_device* dev);
    void applyKeyboardKeymap(wlr_keyboard* kb);
    void refreshKeyboardLayoutName(wlr_keyboard* kb);

    bool handleShortcut(uint32_t mods, xkb_keysym_t sym);
    bool dispatchAction(const QString& action, const QString& command);
    void processCursorMotion(uint32_t timeMsec);

    Server* m_server = nullptr;
    wlr_seat* m_seat = nullptr;
    wlr_cursor* m_cursor = nullptr;
    wlr_xcursor_manager* m_xcursorMgr = nullptr;
    ConfigData m_config;
    QString m_keyboardLayout = QStringLiteral("us");
    wlr_surface* m_exclusiveSurface = nullptr;

    WlrListener m_newInputListener;
    WlrListener m_cursorMotionListener;
    WlrListener m_cursorMotionAbsListener;
    WlrListener m_cursorButtonListener;
    WlrListener m_cursorAxisListener;
    WlrListener m_cursorFrameListener;
    WlrListener m_requestSetCursorListener;
    WlrListener m_requestSetSelectionListener;

    std::vector<std::unique_ptr<KeyboardDevice>> m_keyboards;
};

} // namespace lightwm::comp
