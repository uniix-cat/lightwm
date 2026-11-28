#pragma once

#include "compositor/WlrCompat.hpp"
#include "core/Theme.hpp"

#include <memory>
#include <vector>

namespace lightwm::comp {

struct CompositorOutput {
    wlr_output* wl = nullptr;
    wlr_scene_output* sceneOutput = nullptr;
    wlr_scene_rect* backdropRect = nullptr;

    WlrListener frameListener;
    WlrListener requestStateListener;
    WlrListener destroyListener;
};

// Manages wlroots outputs, layout geometry, per-output backdrops, and scene frame commits.
class OutputPipeline {
public:
    OutputPipeline() = default;
    ~OutputPipeline();
    void shutdown();

    bool init(
        wl_display* display,
        wlr_backend* backend,
        wlr_allocator* allocator,
        wlr_renderer* renderer,
        wlr_scene* scene,
        wlr_scene_tree* backdropLayer,
        const ThemePalette& palette);

    wlr_output_layout* layout() const { return m_layout; }
    void setPalette(const ThemePalette& palette);
    bool primaryOutputBox(wlr_box& outBox) const;
    bool outputBoxAt(double lx, double ly, wlr_box& outBox) const;

private:
    void onNewOutput(wlr_output* output);
    void onOutputFrame(CompositorOutput* entry);
    void onOutputRequestState(CompositorOutput* entry, const wlr_output_event_request_state* ev);
    void onOutputDestroy(CompositorOutput* entry);
    void updateBackdropGeometry(CompositorOutput* entry);

    wl_display* m_display = nullptr;
    wlr_allocator* m_allocator = nullptr;
    wlr_renderer* m_renderer = nullptr;
    wlr_scene* m_scene = nullptr;
    wlr_scene_tree* m_backdropLayer = nullptr;
    wlr_output_layout* m_layout = nullptr;
    wlr_scene_output_layout* m_sceneLayout = nullptr;

    ThemePalette m_palette;
    WlrListener m_newOutputListener;
    std::vector<std::unique_ptr<CompositorOutput>> m_outputs;
};

} // namespace lightwm::comp
