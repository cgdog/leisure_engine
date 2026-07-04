#include "leisure/render/render_texture.h"

#include "leisure/rhi/rhi_device.h"

#include <algorithm>
#include <vector>

namespace leisure {
namespace {

bool IsDepthFormat(RHITextureFormat format) {
    return format == RHITextureFormat::D32_SFLOAT;
}

void AddCandidate(std::vector<RHITextureFormat>& candidates,
                  RHITextureFormat format) {
    if (std::find(candidates.begin(), candidates.end(), format) ==
        candidates.end()) {
        candidates.push_back(format);
    }
}

std::vector<RHITextureFormat> BuildColorCandidates(RHITextureFormat requested) {
    std::vector<RHITextureFormat> candidates;
    AddCandidate(candidates, requested);

    switch (requested) {
    case RHITextureFormat::R16G16B16A16_SFLOAT:
        AddCandidate(candidates, RHITextureFormat::R8G8B8A8_UNORM);
        AddCandidate(candidates, RHITextureFormat::B8G8R8A8_UNORM);
        break;
    case RHITextureFormat::R8G8B8A8_UNORM:
        AddCandidate(candidates, RHITextureFormat::B8G8R8A8_UNORM);
        AddCandidate(candidates, RHITextureFormat::R16G16B16A16_SFLOAT);
        break;
    case RHITextureFormat::B8G8R8A8_UNORM:
        AddCandidate(candidates, RHITextureFormat::R8G8B8A8_UNORM);
        AddCandidate(candidates, RHITextureFormat::R16G16B16A16_SFLOAT);
        break;
    case RHITextureFormat::R8G8B8A8_SRGB:
        AddCandidate(candidates, RHITextureFormat::R8G8B8A8_UNORM);
        AddCandidate(candidates, RHITextureFormat::B8G8R8A8_UNORM);
        AddCandidate(candidates, RHITextureFormat::R16G16B16A16_SFLOAT);
        break;
    case RHITextureFormat::B8G8R8A8_SRGB:
        AddCandidate(candidates, RHITextureFormat::B8G8R8A8_UNORM);
        AddCandidate(candidates, RHITextureFormat::R8G8B8A8_UNORM);
        AddCandidate(candidates, RHITextureFormat::R16G16B16A16_SFLOAT);
        break;
    default:
        AddCandidate(candidates, RHITextureFormat::R16G16B16A16_SFLOAT);
        AddCandidate(candidates, RHITextureFormat::R8G8B8A8_UNORM);
        AddCandidate(candidates, RHITextureFormat::B8G8R8A8_UNORM);
        break;
    }
    return candidates;
}

RHITextureFormatFeatureFlags
RequiredFeaturesForRenderTexture(const RenderTextureDesc& desc) {
    RHITextureFormatFeatureFlags required =
        IsDepthFormat(desc.format)
            ? TextureFormatFeature(RHITextureFormatFeature::DepthAttachment)
            : TextureFormatFeature(RHITextureFormatFeature::ColorAttachment);
    if (desc.sampled) {
        required |= TextureFormatFeature(RHITextureFormatFeature::Sampled);
        if (desc.filter == RHISamplerFilter::Linear) {
            required |=
                TextureFormatFeature(RHITextureFormatFeature::LinearFiltering);
        }
    }
    return required;
}

} // namespace

RenderTextureFormatChoice
ChooseRenderTextureFormat(const IRHIDevice* device,
                          const RenderTextureDesc& desc) {
    RenderTextureFormatChoice choice;
    choice.requested_format = desc.format;
    choice.selected_format = desc.format;
    choice.sampled = desc.sampled;

    if (!device) {
        return choice;
    }

    const RHITextureFormatFeatureFlags required =
        RequiredFeaturesForRenderTexture(desc);
    const std::vector<RHITextureFormat> candidates =
        IsDepthFormat(desc.format) ? std::vector<RHITextureFormat>{desc.format}
                                   : BuildColorCandidates(desc.format);

    choice.selected_format = ChooseSupportedTextureFormat(
        *device, candidates, required, desc.format);
    choice.supported = HasTextureFormatFeatures(
        device->GetTextureFormatFeatures(choice.selected_format), required);
    return choice;
}

RHIFormat ToPipelineAttachmentFormat(RHITextureFormat format) {
    switch (format) {
    case RHITextureFormat::R8G8B8A8_UNORM:
        return RHIFormat::R8G8B8A8_UNORM;
    case RHITextureFormat::R8G8B8A8_SRGB:
        return RHIFormat::R8G8B8A8_SRGB;
    case RHITextureFormat::B8G8R8A8_UNORM:
        return RHIFormat::B8G8R8A8_UNORM;
    case RHITextureFormat::B8G8R8A8_SRGB:
        return RHIFormat::B8G8R8A8_SRGB;
    case RHITextureFormat::R16G16B16A16_SFLOAT:
        return RHIFormat::R16G16B16A16_SFLOAT;
    case RHITextureFormat::D32_SFLOAT:
        return RHIFormat::D32_SFLOAT;
    default:
        return RHIFormat::R8G8B8A8_UNORM;
    }
}

} // namespace leisure
