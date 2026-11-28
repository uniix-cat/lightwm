#include "compositor/OutputPipeline.hpp"

#include <algorithm>
#include <ctime>

namespace lightwm::comp {

OutputPipeline::~OutputPipeline() {
    shutdown();
}

void OutputPipeline::shutdown() {
    m_newOutputListener.detach();
    m_outputs.clear();
    if (m_layout) {
        wlr_output_layout_destroy(m_layout);
        m_layout = nullptr;
    }
}

bool OutputPipeline::init(
    wl_display* display,
    wlr_backend* backend,
    wlr_allocator* allocator,
    wlr_renderer* renderer,
    wlr_scene* scene,
    wlr_scene_tree* backdropLayer,
    const ThemePalette& palette) {
    m_display = display;
    m_allocator = allocator;
    m_renderer = renderer;
    m_scene = scene;
    m_backdropLayer = backdropLayer;
    m_palette = palette;

    m_layout = wlr_output_layout_create(m_display);
    if (!m_layout) return false;

    m_sceneLayout = wlr_scene_attach_output_layout(m_scene, m_layout);
    if (!m_sceneLayout) return false;

    m_newOutputListener.attach(&backend->events.new_output, [this](void* data) {
        onNewOutput(static_cast<wlr_output*>(data));
    });
    return true;
}

void OutputPipeline::setPalette(const ThemePalette& palette) {
    m_palette = palette;
    const float bg[4] = {
        static_cast<float>(m_palette.background.redF()),
        static_cast<float>(m_palette.background.greenF()),
        static_cast<float>(m_palette.background.blueF()),
        1.0f,
    };
    for (auto& out : m_outputs) {
        if (out->backdropRect) {
            wlr_scene_rect_set_color(out->backdropRect, bg);
        }
    }
}

void OutputPipeline::onNewOutput(wlr_output* output) {
    if (!wlr_output_init_render(output, m_allocator, m_renderer)) {
        wlr_log(WLR_ERROR, "Failed to initialize render for output %s", output->name);
        return;
    }

    wlr_output_state state{};
    wlr_output_state_init(&state);
    wlr_output_state_set_enabled(&state, true);
    if (wlr_output_mode* mode = wlr_output_preferred_mode(output)) {
        wlr_output_state_set_mode(&state, mode);
    }
    wlr_output_commit_state(output, &state);
    wlr_output_state_finish(&state);

    auto entry = std::make_unique<CompositorOutput>();
    entry->wl = output;

    wlr_output_layout_output* layoutOut = wlr_output_layout_add_auto(m_layout, output);
    entry->sceneOutput = wlr_scene_output_create(m_scene, output);
    if (layoutOut && entry->sceneOutput) {
        wlr_scene_output_layout_add_output(m_sceneLayout, layoutOut, entry->sceneOutput);
    }

    const float bg[4] = {
        static_cast<float>(m_palette.background.redF()),
        static_cast<float>(m_palette.background.greenF()),
        static_cast<float>(m_palette.background.blueF()),
        1.0f,
    };
    entry->backdropRect = wlr_scene_rect_create(m_backdropLayer, 1280, 720, bg);

    CompositorOutput* raw = entry.get();
    entry->frameListener.attach(&output->events.frame, [this, raw](void*) {
        onOutputFrame(raw);
    });
    entry->requestStateListener.attach(&output->events.request_state, [this, raw](void* data) {
        onOutputRequestState(raw, static_cast<const wlr_output_event_request_state*>(data));
    });
    entry->destroyListener.attach(&output->events.destroy, [this, raw](void*) {
        onOutputDestroy(raw);
    });

    updateBackdropGeometry(raw);
    m_outputs.push_back(std::move(entry));
}

void OutputPipeline::updateBackdropGeometry(CompositorOutput* entry) {
    if (!entry || !entry->wl || !entry->backdropRect) return;
    wlr_box box{};
    wlr_output_layout_get_box(m_layout, entry->wl, &box);
    if (box.width > 0 && box.height > 0) {
        wlr_scene_node_set_position(&entry->backdropRect->node, box.x, box.y);
        wlr_scene_rect_set_size(entry->backdropRect, box.width, box.height);
    }
}

void OutputPipeline::onOutputFrame(CompositorOutput* entry) {
    if (!entry || !entry->sceneOutput) return;
    wlr_scene_output_commit(entry->sceneOutput, nullptr);
    timespec now{};
    clock_gettime(CLOCK_MONOTONIC, &now);
    wlr_scene_output_send_frame_done(entry->sceneOutput, &now);
}

void OutputPipeline::onOutputRequestState(
    CompositorOutput* entry,
    const wlr_output_event_request_state* ev) {
    if (!entry || !ev) return;
    wlr_output_commit_state(entry->wl, ev->state);
    updateBackdropGeometry(entry);
}

void OutputPipeline::onOutputDestroy(CompositorOutput* entry) {
    if (!entry) return;
    entry->frameListener.detach();
    entry->requestStateListener.detach();
    entry->destroyListener.detach();
    if (entry->backdropRect) {
        wlr_scene_node_destroy(&entry->backdropRect->node);
        entry->backdropRect = nullptr;
    }
    m_outputs.erase(
        std::remove_if(m_outputs.begin(), m_outputs.end(),
                       [entry](const auto& ptr) { return ptr.get() == entry; }),
        m_outputs.end());
}

bool OutputPipeline::primaryOutputBox(wlr_box& outBox) const {
    if (m_outputs.empty() || !m_layout) return false;
    wlr_output_layout_get_box(m_layout, m_outputs.front()->wl, &outBox);
    return outBox.width > 0 && outBox.height > 0;
}

bool OutputPipeline::outputBoxAt(double lx, double ly, wlr_box& outBox) const {
    if (!m_layout) return false;
    wlr_output* out = wlr_output_layout_output_at(m_layout, lx, ly);
    if (!out) return primaryOutputBox(outBox);
    wlr_output_layout_get_box(m_layout, out, &outBox);
    return outBox.width > 0 && outBox.height > 0;
}

} // namespace lightwm::comp
