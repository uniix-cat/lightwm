#pragma once

// Isolated C++20 compatibility header for C99 wlroots 0.20 headers.
// All wlroots includes in src/compositor/ must go through this header.

#ifndef WLR_USE_UNSTABLE
#define WLR_USE_UNSTABLE
#endif

#include <wayland-server-core.h>
#include <xkbcommon/xkbcommon.h>

#include <stdbool.h>
#include <stdint.h>
#include <sys/types.h>
#include <functional>
#include <type_traits>
#include <utility>

extern "C" {
// Wrap color.h first before wlr_output.h pulls it in, avoiding C99 `[static N]` syntax errors in C++.
#define static
#include <wlr/render/color.h>
#undef static

#include <wlr/backend.h>
#include <wlr/backend/libinput.h>
#include <wlr/render/allocator.h>
#include <wlr/render/egl.h>
#include <wlr/render/gles2.h>
#include <wlr/render/swapchain.h>
#include <wlr/render/wlr_renderer.h>
#include <wlr/types/wlr_buffer.h>
#include <wlr/types/wlr_compositor.h>
#include <wlr/types/wlr_cursor.h>
#include <wlr/types/wlr_data_device.h>
#include <wlr/types/wlr_fractional_scale_v1.h>
#include <wlr/types/wlr_input_device.h>
#include <wlr/types/wlr_keyboard.h>
#include <wlr/types/wlr_linux_dmabuf_v1.h>
#include <wlr/types/wlr_output.h>
#include <wlr/types/wlr_output_layout.h>
#include <wlr/types/wlr_output_management_v1.h>
#include <wlr/types/wlr_pointer.h>
#include <wlr/types/wlr_pointer_gestures_v1.h>
#include <wlr/types/wlr_primary_selection_v1.h>
#include <wlr/types/wlr_screencopy_v1.h>
#include <wlr/types/wlr_seat.h>
#include <wlr/types/wlr_session_lock_v1.h>
#include <wlr/types/wlr_shm.h>
#include <wlr/types/wlr_subcompositor.h>
#include <wlr/types/wlr_viewporter.h>
#include <wlr/types/wlr_xcursor_manager.h>
#include <wlr/types/wlr_xdg_decoration_v1.h>
#include <wlr/types/wlr_xdg_output_v1.h>
#include <wlr/types/wlr_xdg_shell.h>
#include <wlr/util/box.h>
#include <wlr/util/edges.h>
#include <wlr/util/log.h>
#include <xcb/xcb.h>
#include <xcb/xcb_ewmh.h>
#include <xcb/xcb_icccm.h>

// Wrap xwayland.h for `class`, wlr_scene.h for `[static 4]`, and wlr_layer_shell_v1.h for `namespace`.
#define class wlr_class
#define static
#define namespace wlr_namespace
#include <wlr/xwayland.h>
#include <wlr/types/wlr_scene.h>
#include <wlr/types/wlr_layer_shell_v1.h>
#undef namespace
#undef static
#undef class
}

namespace lightwm::comp {

// Safe C++ wrapper around wl_listener. Keeps standard-layout `raw` with wl_listener at offset 0.
struct WlrListener {
    struct Raw {
        wl_listener wl{};
        WlrListener* owner = nullptr;
    };
    static_assert(std::is_standard_layout_v<Raw>);

    Raw raw{};
    std::function<void(void*)> callback;

    WlrListener() {
        wl_list_init(&raw.wl.link);
        raw.owner = this;
    }
    ~WlrListener() { detach(); }

    WlrListener(const WlrListener&) = delete;
    WlrListener& operator=(const WlrListener&) = delete;

    void attach(wl_signal* signal, std::function<void(void*)> fn) {
        detach();
        raw.owner = this;
        callback = std::move(fn);
        raw.wl.notify = [](wl_listener* l, void* data) {
            auto* r = reinterpret_cast<Raw*>(l);
            if (r && r->owner && r->owner->callback) {
                auto fn = r->owner->callback;
                fn(data);
            }
        };
        wl_signal_add(signal, &raw.wl);
    }

    void detach() {
        if (!wl_list_empty(&raw.wl.link)) {
            wl_list_remove(&raw.wl.link);
            wl_list_init(&raw.wl.link);
        }
        callback = nullptr;
    }
};

} // namespace lightwm::comp
