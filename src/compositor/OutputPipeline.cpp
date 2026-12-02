#include "compositor/OutputPipeline.hpp"

#include <QJsonObject>
#include <algorithm>
#include <cmath>
#include <ctime>

namespace lightwm::comp {

OutputPipeline::~OutputPipeline() {
    shutdown();
}

void OutputPipeline::shutdown() {
    m_newOutputListener.detach();
    m_mgrApplyListener.detach();
    m_mgrTestListener.detach();
    for (auto& out : m_outputs) {
        if (out->swapchain) {
            wlr_swapchain_destroy(out->swapchain);
            out->swapchain = nullptr;
        }
    }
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
    const ThemePalette& palette,
    const QMap<QString, double>& desiredScales,
    RelayoutFn onRelayout,
    OutputsChangedFn onOutputsChanged,
    CustomRenderFn onCustomRender,
    OutputDestroyFn onOutputDestroy) {
    m_display = display;
    m_allocator = allocator;
    m_renderer = renderer;
    m_scene = scene;
    m_backdropLayer = backdropLayer;
    m_palette = palette;
    m_desiredScales = desiredScales;
    m_onRelayout = std::move(onRelayout);
    m_onOutputsChanged = std::move(onOutputsChanged);
    m_onCustomRender = std::move(onCustomRender);
    m_onOutputDestroy = std::move(onOutputDestroy);

    m_layout = wlr_output_layout_create(m_display);
    if (!m_layout) return false;

    m_sceneLayout = wlr_scene_attach_output_layout(m_scene, m_layout);
    if (!m_sceneLayout) return false;

    m_xdgOutputMgr = wlr_xdg_output_manager_v1_create(m_display, m_layout);
    m_outputMgr = wlr_output_manager_v1_create(m_display);
    if (m_outputMgr) {
        m_mgrApplyListener.attach(&m_outputMgr->events.apply, [this](void* data) {
            onManagerConfig(static_cast<wlr_output_configuration_v1*>(data), false);
        });
        m_mgrTestListener.attach(&m_outputMgr->events.test, [this](void* data) {
            onManagerConfig(static_cast<wlr_output_configuration_v1*>(data), true);
        });
    }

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
    scheduleFrame();
}

void OutputPipeline::applyDesiredScales(const QMap<QString, double>& desiredScales) {
    m_desiredScales = desiredScales;
    bool anyChanged = false;
    for (auto& out : m_outputs) {
        const QString name = QString::fromUtf8(out->wl->name ? out->wl->name : "");
        if (!m_desiredScales.contains(name)) continue;
        const float targetScale = static_cast<float>(std::clamp(m_desiredScales.value(name), 0.5, 4.0));
        if (std::abs(out->wl->scale - targetScale) > 0.005f) {
            wlr_output_state state{};
            wlr_output_state_init(&state);
            wlr_output_state_set_scale(&state, targetScale);
            if (wlr_output_commit_state(out->wl, &state)) {
                updateOutputGeometry(out.get());
                anyChanged = true;
            }
            wlr_output_state_finish(&state);
        }
    }
    if (anyChanged) {
        publishOutputManagerConfig();
        if (m_onOutputsChanged) m_onOutputsChanged();
        scheduleFrame();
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
    const QString qName = QString::fromUtf8(output->name ? output->name : "");
    if (m_desiredScales.contains(qName)) {
        wlr_output_state_set_scale(&state, static_cast<float>(std::clamp(m_desiredScales.value(qName), 0.5, 4.0)));
    }
    wlr_output_commit_state(output, &state);
    wlr_output_state_finish(&state);

    wlr_output_create_global(output, m_display);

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

    m_outputs.push_back(std::move(entry));
    updateOutputGeometry(raw);
    publishOutputManagerConfig();
    if (m_onOutputsChanged) m_onOutputsChanged();
}

void OutputPipeline::updateOutputGeometry(CompositorOutput* entry) {
    if (!entry || !entry->wl || !m_layout) return;
    wlr_box box{};
    wlr_output_layout_get_box(m_layout, entry->wl, &box);
    entry->fullBox = box;
    if (entry->usableBox.width <= 0 || entry->usableBox.height <= 0 ||
        entry->usableBox.x != box.x || entry->usableBox.y != box.y) {
        entry->usableBox = box;
    }
    if (entry->backdropRect && box.width > 0 && box.height > 0) {
        wlr_scene_node_set_position(&entry->backdropRect->node, box.x, box.y);
        wlr_scene_rect_set_size(entry->backdropRect, box.width, box.height);
    }
    if (m_onRelayout) m_onRelayout(entry);
    scheduleFrame(entry->wl);
}

void OutputPipeline::setUsableBox(wlr_output* output, const wlr_box& usable) {
    if (CompositorOutput* entry = findByWlr(output)) {
        entry->usableBox = usable;
        if (m_onRelayout) m_onRelayout(entry);
    }
}

wlr_box OutputPipeline::fullBox(wlr_output* output) const {
    wlr_box box{};
    if (output && m_layout) {
        wlr_output_layout_get_box(m_layout, output, &box);
    }
    return box;
}

void OutputPipeline::scheduleFrame(wlr_output* output) {
    if (output) {
        wlr_output_schedule_frame(output);
        return;
    }
    for (const auto& out : m_outputs) {
        if (out->wl && out->wl->enabled) {
            wlr_output_schedule_frame(out->wl);
        }
    }
}

void OutputPipeline::onOutputFrame(CompositorOutput* entry) {
    if (!entry || !entry->wl) return;
    timespec now{};
    clock_gettime(CLOCK_MONOTONIC, &now);

    if (m_onCustomRender && m_onCustomRender(entry)) {
        struct NotifyCtx {
            wlr_output* out;
            wlr_box fullBox;
            timespec when;
            int prefScale;
            bool preferIntegerScaling;
        } ctx{
            entry->wl,
            entry->fullBox,
            now,
            std::max(1, static_cast<int>(std::ceil(entry->wl->scale > 0.0 ? entry->wl->scale : 1.0))),
            m_preferIntegerScaling,
        };
        wlr_scene_node_for_each_buffer(
            &m_scene->tree.node,
            [](wlr_scene_buffer* sb, int lx, int ly, void* data) {
                auto* c = static_cast<NotifyCtx*>(data);
                wlr_scene_surface* ss = wlr_scene_surface_try_from_buffer(sb);
                if (!ss || !ss->surface) return;
                const int w = sb->dst_width > 0 ? sb->dst_width : ss->surface->current.width;
                const int h = sb->dst_height > 0 ? sb->dst_height : ss->surface->current.height;
                const bool overlaps =
                    lx < c->fullBox.x + c->fullBox.width &&
                    lx + w > c->fullBox.x &&
                    ly < c->fullBox.y + c->fullBox.height &&
                    ly + h > c->fullBox.y;
                if (!overlaps) return;
                wlr_surface_send_enter(ss->surface, c->out);
                const float outScale = c->out->scale > 0.0f ? c->out->scale : 1.0f;
                // In integer-scaling mode tell fractional-scale clients to render
                // at the next integer scale (e.g. 2.0 instead of 1.25); the
                // compositor then downsamples, which keeps glyph hinting on the
                // pixel grid and avoids the soft text produced by native 1.25x
                // rasterisation.
                const double fracScale =
                    c->preferIntegerScaling ? static_cast<double>(c->prefScale) : static_cast<double>(outScale);
                wlr_fractional_scale_v1_notify_scale(ss->surface, fracScale);
                wlr_surface_set_preferred_buffer_scale(ss->surface, c->prefScale);
                wlr_surface_send_frame_done(ss->surface, &c->when);
            },
            &ctx);
        return;
    }

    if (!entry->sceneOutput) return;
    wlr_scene_output_commit(entry->sceneOutput, nullptr);
    wlr_scene_output_send_frame_done(entry->sceneOutput, &now);
}

void OutputPipeline::onOutputRequestState(
    CompositorOutput* entry,
    const wlr_output_event_request_state* ev) {
    if (!entry || !ev) return;
    wlr_output_commit_state(entry->wl, ev->state);
    updateOutputGeometry(entry);
    publishOutputManagerConfig();
    if (m_onOutputsChanged) m_onOutputsChanged();
}

void OutputPipeline::onOutputDestroy(CompositorOutput* entry) {
    if (!entry) return;
    entry->frameListener.detach();
    entry->requestStateListener.detach();
    entry->destroyListener.detach();
    if (m_onOutputDestroy && entry->wl) {
        m_onOutputDestroy(entry->wl);
    }
    if (entry->swapchain) {
        wlr_swapchain_destroy(entry->swapchain);
        entry->swapchain = nullptr;
    }
    if (entry->backdropRect) {
        wlr_scene_node_destroy(&entry->backdropRect->node);
        entry->backdropRect = nullptr;
    }
    m_outputs.erase(
        std::remove_if(m_outputs.begin(), m_outputs.end(),
                       [entry](const auto& ptr) { return ptr.get() == entry; }),
        m_outputs.end());
    publishOutputManagerConfig();
    if (m_onOutputsChanged) m_onOutputsChanged();
}

void OutputPipeline::onManagerConfig(wlr_output_configuration_v1* cfg, bool testOnly) {
    if (!cfg) return;
    size_t statesLen = 0;
    wlr_backend_output_state* states = wlr_output_configuration_v1_build_state(cfg, &statesLen);
    if (!states) {
        wlr_output_configuration_v1_send_failed(cfg);
        wlr_output_configuration_v1_destroy(cfg);
        return;
    }

    bool ok = true;
    for (size_t i = 0; i < statesLen; ++i) {
        wlr_output_state_set_enabled(&states[i].base, states[i].base.enabled);
        if (testOnly) {
            if (!wlr_output_test_state(states[i].output, &states[i].base)) {
                ok = false;
                break;
            }
        } else {
            if (!wlr_output_commit_state(states[i].output, &states[i].base)) {
                ok = false;
            }
        }
        wlr_output_state_finish(&states[i].base);
    }
    std::free(states);

    if (!testOnly && ok) {
        wlr_output_configuration_head_v1* head = nullptr;
        wl_list_for_each(head, &cfg->heads, link) {
            if (head->state.enabled) {
                wlr_output_layout_add(m_layout, head->state.output, head->state.x, head->state.y);
            }
        }
        for (auto& out : m_outputs) {
            updateOutputGeometry(out.get());
        }
        publishOutputManagerConfig();
        if (m_onOutputsChanged) m_onOutputsChanged();
    }

    if (ok) {
        wlr_output_configuration_v1_send_succeeded(cfg);
    } else {
        wlr_output_configuration_v1_send_failed(cfg);
    }
    wlr_output_configuration_v1_destroy(cfg);
}

void OutputPipeline::publishOutputManagerConfig() {
    if (!m_outputMgr) return;
    wlr_output_configuration_v1* cfg = wlr_output_configuration_v1_create();
    if (!cfg) return;
    for (const auto& out : m_outputs) {
        if (!out->wl) continue;
        auto* head = wlr_output_configuration_head_v1_create(cfg, out->wl);
        if (head && m_layout) {
            wlr_box box{};
            wlr_output_layout_get_box(m_layout, out->wl, &box);
            head->state.x = box.x;
            head->state.y = box.y;
        }
    }
    wlr_output_manager_v1_set_configuration(m_outputMgr, cfg);
}

CompositorOutput* OutputPipeline::primaryOutput() const {
    return m_outputs.empty() ? nullptr : m_outputs.front().get();
}

CompositorOutput* OutputPipeline::findByWlr(wlr_output* output) const {
    for (const auto& out : m_outputs) {
        if (out->wl == output) return out.get();
    }
    return nullptr;
}

CompositorOutput* OutputPipeline::outputAt(double lx, double ly) const {
    if (!m_layout) return primaryOutput();
    wlr_output* out = wlr_output_layout_output_at(m_layout, lx, ly);
    return out ? findByWlr(out) : primaryOutput();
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

QJsonArray OutputPipeline::outputsJson() const {
    QJsonArray arr;
    for (const auto& out : m_outputs) {
        if (!out->wl || !out->wl->name) continue;
        QJsonObject obj;
        obj.insert(QStringLiteral("name"), QString::fromUtf8(out->wl->name));
        obj.insert(QStringLiteral("description"),
                   QString::fromUtf8(out->wl->description ? out->wl->description : ""));
        obj.insert(QStringLiteral("enabled"), out->wl->enabled);
        obj.insert(QStringLiteral("width"), out->wl->width);
        obj.insert(QStringLiteral("height"), out->wl->height);
        obj.insert(QStringLiteral("refresh"), static_cast<int>(std::lround(out->wl->refresh / 1000.0)));
        const double s = out->wl->scale > 0.0 ? static_cast<double>(out->wl->scale) : 1.0;
        obj.insert(QStringLiteral("scale"), s);
        obj.insert(QStringLiteral("logicalWidth"), static_cast<int>(std::lround(out->wl->width / s)));
        obj.insert(QStringLiteral("logicalHeight"), static_cast<int>(std::lround(out->wl->height / s)));
        arr.append(obj);
    }
    return arr;
}

} // namespace lightwm::comp
