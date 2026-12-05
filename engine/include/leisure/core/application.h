#pragma once

#include <functional>
#include <utility>

namespace leisure {

class Engine;
class OverlayUI;
class RenderGraph;
class ToolUI;
struct RenderFrameData;

/**
 * Owning callback bundle for small applications and examples.
 *
 * Pass the completed bundle to Engine::Run. Engine owns the moved callbacks
 * for exactly that Run invocation through a local Application adapter, so a
 * callback cannot be silently replaced by a later setter.
 */
struct ApplicationCallbacks {
    std::function<void(Engine&)> on_start;
    std::function<void(float)> on_update;
    std::function<void(ToolUI&)> on_tool_ui;
    std::function<void(OverlayUI&, const RenderFrameData&)> on_overlay_ui;
    std::function<void(RenderGraph&, const RenderFrameData&)> on_render_graph;
    std::function<bool()> on_close_request;
    std::function<void()> on_suspended_tick;
    std::function<void(Engine&)> on_shutdown;
};

/**
 * @brief Optional high-level application lifecycle for game code.
 *
 * Engine subsystems are initialized before OnStart is called. OnUpdate runs
 * once per frame before physics, scene-node scripts, and render-frame
 * extraction. OnShutdown is called while engine subsystems are still alive.
 */
class Application {
public:
    /** Creates an override-based application with no callback adapter. */
    Application() = default;
    /** Creates a lifecycle adapter from one complete callback bundle. */
    explicit Application(ApplicationCallbacks callbacks)
        : callbacks_(std::move(callbacks)) {}

    /** Allows destruction through an Application pointer. */
    virtual ~Application() = default;

    /** Called once after Engine initialization and before the first frame. */
    virtual void OnStart(Engine& engine) {
        if (callbacks_.on_start) {
            callbacks_.on_start(engine);
        }
    }
    /** Called once per frame before physics and Scene scripts. */
    virtual void OnUpdate(Engine&, float delta_time) {
        if (callbacks_.on_update) {
            callbacks_.on_update(delta_time);
        }
    }
    /** Builds development UI before the simulation update. */
    virtual void OnToolUI(Engine&, ToolUI& ui) {
        if (callbacks_.on_tool_ui) {
            callbacks_.on_tool_ui(ui);
        }
    }
    /** Builds runtime overlay commands after Scene extraction. */
    virtual void OnOverlayUI(Engine&, OverlayUI& ui,
                             const RenderFrameData& frame_data) {
        if (callbacks_.on_overlay_ui) {
            callbacks_.on_overlay_ui(ui, frame_data);
        }
    }
    /** Declares application-owned RenderGraph passes for the current frame. */
    virtual void OnRenderGraph(Engine&, RenderGraph& graph,
                               const RenderFrameData& frame_data) {
        if (callbacks_.on_render_graph) {
            callbacks_.on_render_graph(graph, frame_data);
        }
    }
    /** Returns false to cancel a platform window close request. */
    virtual bool OnCloseRequest(Engine&) {
        return callbacks_.on_close_request ? callbacks_.on_close_request()
                                           : true;
    }
    /** Performs lightweight host work during hidden/minimized/manual or
     * opted-in display-off suspension. No normal application/audio update or
     * GPU phase runs. Pump deadlines/host commands here; applications own any
     * desired audio muting. Do not submit rendering work from this callback. */
    virtual void OnSuspendedTick(Engine&) {
        if (callbacks_.on_suspended_tick) {
            callbacks_.on_suspended_tick();
        }
    }
    /** Called once while Engine subsystems are still available. */
    virtual void OnShutdown(Engine& engine) {
        if (callbacks_.on_shutdown) {
            callbacks_.on_shutdown(engine);
        }
    }

private:
    ApplicationCallbacks callbacks_;
};

}  // namespace leisure
