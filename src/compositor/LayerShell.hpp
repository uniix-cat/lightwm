#pragma once

#include "compositor/WlrCompat.hpp"

#include <functional>
#include <memory>
#include <unordered_set>
#include <vector>

namespace lightwm::comp {

struct LayerSurfaceItem {
    wlr_layer_surface_v1* wl = nullptr;
    wlr_scene_layer_surface_v1* sceneLayer = nullptr;
    wlr_scene_tree* popupLayer = nullptr;
    bool mapped = false;

    WlrListener mapListener;
    WlrListener unmapListener;
    WlrListener commitListener;
    WlrListener surfaceDestroyListener;
    WlrListener newPopupListener;
    WlrListener destroyListener;
};

struct LayerPopupItem {
    wlr_xdg_popup* popup = nullptr;
    wlr_scene_tree* sceneTree = nullptr;
    WlrListener commitListener;
    WlrListener surfaceDestroyListener;
    WlrListener destroyListener;
};

// Manages wlr-layer-shell-v1 surfaces across 4 scene layers and computes per-output usableArea.
class LayerShellController {
public:
    using OutputLookupFn = std::function<wlr_output*(wlr_output* preferred)>;
    using OutputBoxFn = std::function<wlr_box(wlr_output*)>;
    using UsableAreaFn = std::function<void(wlr_output*, const wlr_box& usable)>;
    using FocusFn = std::function<void(wlr_surface* exclusiveSurface)>;
    using FrameScheduleFn = std::function<void(wlr_output*)>;

    LayerShellController() = default;
    ~LayerShellController();

    bool init(
        wl_display* display,
        wlr_scene_tree* bgLayer,
        wlr_scene_tree* bottomLayer,
        wlr_scene_tree* topLayer,
        wlr_scene_tree* overlayLayer,
        OutputLookupFn ensureOutput,
        OutputBoxFn getFullBox,
        UsableAreaFn onUsableArea,
        FocusFn onExclusiveFocus,
        FrameScheduleFn onScheduleFrame = {});

    void shutdown();
    void arrangeOutput(wlr_output* output);
    bool setOutputFullscreen(wlr_output* output, bool fullscreen);

    wlr_surface* surfaceAt(
        double lx,
        double ly,
        bool overlayAndTopOnly,
        double* outSx,
        double* outSy,
        bool* outKeyboardInteractive) const;

    wlr_surface* activeExclusiveSurface() const;

private:
    wlr_scene_tree* treeForLayer(zwlr_layer_shell_v1_layer layer) const;
    void syncTopLayerVisibility(wlr_output* output);
    void onNewLayerSurface(wlr_layer_surface_v1* surface);
    void onNewPopup(LayerSurfaceItem* parent, wlr_xdg_popup* popup);

    wlr_layer_shell_v1* m_shell = nullptr;
    wlr_scene_tree* m_bgLayer = nullptr;
    wlr_scene_tree* m_bottomLayer = nullptr;
    wlr_scene_tree* m_topLayer = nullptr;
    wlr_scene_tree* m_overlayLayer = nullptr;

    OutputLookupFn m_ensureOutput;
    OutputBoxFn m_getFullBox;
    UsableAreaFn m_onUsableArea;
    FocusFn m_onExclusiveFocus;
    FrameScheduleFn m_onScheduleFrame;

    WlrListener m_newSurfaceListener;
    std::vector<std::unique_ptr<LayerSurfaceItem>> m_surfaces;
    std::unordered_set<wlr_output*> m_fullscreenOutputs;
};

} // namespace lightwm::comp
