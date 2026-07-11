#pragma once

#include "leisure/render/render_graph.h"

namespace leisure {

    /** Logical outputs produced by a scene-rendering RenderGraph sub-pipeline.
     */
    struct SceneRenderGraphOutputs {
        /** HDR scene color consumed by lighting-independent post effects. */
        RenderGraphTextureView color_hdr;
        /** Scene depth available to depth-aware post effects. */
        RenderGraphTextureView depth;
        /** Stable camera/view identity used by temporal effect history. */
        uint64_t view_id = 0;

        bool IsValid() const { return color_hdr.IsValid() && depth.IsValid(); }
    };

    /** Logical display-referred output produced by post processing. */
    struct DisplayRenderGraphOutput {
        RenderGraphTextureView color;

        bool IsValid() const { return color.IsValid(); }
    };

} // namespace leisure
