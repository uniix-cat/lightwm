#pragma once

#include "compositor/WlrCompat.hpp"
#include "core/Theme.hpp"

#include <QJsonArray>
#include <QMap>
#include <QString>
#include <functional>
#include <memory>
#include <vector>

namespace lightwm::comp {

struct CompositorOutput {
    wlr_output* wl = nullptr;
    wlr_scene_output* sceneOutput = nullptr;
    wlr_scene_rect* backdropRect = nullptr;
    wlr_swapchain* swapchain = nullptr;

    wlr_box fullBox{};
    wlr_box usableBox{};
    int activeWorkspace = 1;

    WlrListener frameListener;
    WlrListener requestStateListener;
    WlrListener destroyListener;
};

// Manages wlroots outputs, layout, fractional scales, wlr_output_manager_v1, xdg_output_v1, and frame commits.
class OutputPipeline {
public:
    using RelayoutFn = std::function<void(CompositorOutput*)>;
    using OutputsChangedFn = std::function<void()>;
    using CustomRenderFn = std::function<bool(CompositorOutput*)>;
    using OutputDestroyFn = std::function<void(wlr_output*)>;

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
        const ThemePalette& palette,
        const QMap<QString, double>& desiredScales,
        RelayoutFn onRelayout,
        OutputsChangedFn onOutputsChanged,
        CustomRenderFn onCustomRender = {},
        OutputDestroyFn onOutputDestroy = {});

    wlr_output_layout* layout() const { return m_layout; }
    void setPalette(const ThemePalette& palette);
    void applyDesiredScales(const QMap<QString, double>& desiredScales);

    void setUsableBox(wlr_output* output, const wlr_box& usable);
    void setPreferIntegerScaling(bool enabled) { m_preferIntegerScaling = enabled; }
    void scheduleFrame(wlr_output* output = nullptr);
    wlr_box fullBox(wlr_output* output) const;

    CompositorOutput* primaryOutput() const;
    CompositorOutput* findByWlr(wlr_output* output) const;
    CompositorOutput* outputAt(double lx, double ly) const;
    const std::vector<std::unique_ptr<CompositorOutput>>& outputs() const { return m_outputs; }

    bool primaryOutputBox(wlr_box& outBox) const;
    bool outputBoxAt(double lx, double ly, wlr_box& outBox) const;
    QJsonArray outputsJson() const;

private:
    void onNewOutput(wlr_output* output);
    void onOutputFrame(CompositorOutput* entry);
    void onOutputRequestState(CompositorOutput* entry, const wlr_output_event_request_state* ev);
    void onOutputDestroy(CompositorOutput* entry);
    void onManagerConfig(wlr_output_configuration_v1* cfg, bool testOnly);

    void updateOutputGeometry(CompositorOutput* entry);
    void publishOutputManagerConfig();

    wl_display* m_display = nullptr;
    wlr_allocator* m_allocator = nullptr;
    wlr_renderer* m_renderer = nullptr;
    wlr_scene* m_scene = nullptr;
    wlr_scene_tree* m_backdropLayer = nullptr;
    wlr_output_layout* m_layout = nullptr;
    wlr_scene_output_layout* m_sceneLayout = nullptr;
    wlr_output_manager_v1* m_outputMgr = nullptr;
    wlr_xdg_output_manager_v1* m_xdgOutputMgr = nullptr;

    ThemePalette m_palette;
    QMap<QString, double> m_desiredScales;
    bool m_preferIntegerScaling = true;
    RelayoutFn m_onRelayout;
    OutputsChangedFn m_onOutputsChanged;
    CustomRenderFn m_onCustomRender;
    OutputDestroyFn m_onOutputDestroy;

    WlrListener m_newOutputListener;
    WlrListener m_mgrApplyListener;
    WlrListener m_mgrTestListener;
    std::vector<std::unique_ptr<CompositorOutput>> m_outputs;
};

} // namespace lightwm::comp
