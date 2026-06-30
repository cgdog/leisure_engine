#include "leisure/scene/mesh_renderer.h"

#include <algorithm>
#include <utility>

namespace leisure {

MeshRenderer::MeshRenderer() {
    slots_.resize(1);
}

void MeshRenderer::SetSubmeshCount(size_t count) {
    slots_.resize(std::max<size_t>(1, count));
}

MeshRenderer::SubmeshSlot* MeshRenderer::GetSubmeshSlot(size_t index) {
    return index < slots_.size() ? &slots_[index] : nullptr;
}

const MeshRenderer::SubmeshSlot* MeshRenderer::GetSubmeshSlot(
    size_t index) const {
    return index < slots_.size() ? &slots_[index] : nullptr;
}

void MeshRenderer::SetMesh(MeshHandle mesh) {
    mesh_ = mesh;
    EnsureSubmeshSlot(0).mesh = mesh;
}

MeshHandle MeshRenderer::GetMesh() const {
    return mesh_ != INVALID_MESH ? mesh_ : DefaultSlot().mesh;
}

void MeshRenderer::SetSubmeshMesh(size_t slot, MeshHandle mesh) {
    EnsureSubmeshSlot(slot).mesh = mesh;
}

void MeshRenderer::SetPipeline(PipelineHandle pipeline) {
    EnsureSubmeshSlot(0).pipeline = pipeline;
}

PipelineHandle MeshRenderer::GetPipeline() const {
    return DefaultSlot().pipeline;
}

PipelineHandle MeshRenderer::GetResolvedPipeline(size_t slot) const {
    const SubmeshSlot* submesh = GetSubmeshSlot(slot);
    if (!submesh) {
        return INVALID_PIPELINE;
    }
    if (submesh->material &&
        submesh->material->GetPipelineHandle() != INVALID_PIPELINE) {
        return submesh->material->GetPipelineHandle();
    }
    return submesh->pipeline;
}

void MeshRenderer::SetSubmeshPipeline(size_t slot, PipelineHandle pipeline) {
    EnsureSubmeshSlot(slot).pipeline = pipeline;
}

void MeshRenderer::SetTexture(TextureHandle texture) {
    SetSubmeshTexture(0, texture);
}

TextureHandle MeshRenderer::GetTexture() const {
    return DefaultSlot().texture;
}

void MeshRenderer::SetSubmeshTexture(size_t slot, TextureHandle texture) {
    SubmeshSlot& submesh = EnsureSubmeshSlot(slot);
    submesh.texture = texture;
    submesh.material_parameters.SetTexture("gTexture", texture);
}

void MeshRenderer::SetMaterial(std::shared_ptr<Material> material) {
    SetSubmeshMaterial(0, std::move(material));
}

void MeshRenderer::SetMaterial(const Material& material) {
    SetSubmeshMaterial(0, material);
}

Material* MeshRenderer::GetMaterial() {
    return GetSubmeshMaterial(0);
}

const Material* MeshRenderer::GetMaterial() const {
    return GetSubmeshMaterial(0);
}

std::shared_ptr<Material> MeshRenderer::GetMaterialResource() const {
    return GetSubmeshMaterialResource(0);
}

void MeshRenderer::SetSubmeshMaterial(
    size_t slot, std::shared_ptr<Material> material) {
    SubmeshSlot& submesh = EnsureSubmeshSlot(slot);
    submesh.material = std::move(material);
    submesh.material_parameters = {};
    if (submesh.texture != INVALID_TEXTURE) {
        submesh.material_parameters.SetTexture("gTexture", submesh.texture);
    }
}

void MeshRenderer::SetSubmeshMaterial(size_t slot, const Material& material) {
    SetSubmeshMaterial(slot, std::make_shared<Material>(material));
}

Material* MeshRenderer::GetSubmeshMaterial(size_t slot) {
    SubmeshSlot* submesh = GetSubmeshSlot(slot);
    return submesh ? submesh->material.get() : nullptr;
}

const Material* MeshRenderer::GetSubmeshMaterial(size_t slot) const {
    const SubmeshSlot* submesh = GetSubmeshSlot(slot);
    return submesh ? submesh->material.get() : nullptr;
}

std::shared_ptr<Material> MeshRenderer::GetSubmeshMaterialResource(
    size_t slot) const {
    const SubmeshSlot* submesh = GetSubmeshSlot(slot);
    return submesh ? submesh->material : nullptr;
}

void MeshRenderer::SetLighting(const LightingParams& lighting) {
    lighting_ = lighting;
    for (SubmeshSlot& slot : slots_) {
        slot.material_parameters.SetVector3("lightDir", lighting.light_dir);
        slot.material_parameters.SetVector3("lightColor", lighting.light_color);
        slot.material_parameters.SetVector3(
            "ambientColor", lighting.ambient_color);
        slot.material_parameters.SetVector3("cameraPos", lighting.camera_pos);
        slot.material_parameters.SetFloat("shininess", lighting.shininess);
        slot.material_parameters.SetInt("useTexture", lighting.use_texture);
    }
}

void MeshRenderer::SetViewProjection(const Mat4& view_projection,
                                     const Vec3& camera_position,
                                     float time) {
    frame_.view_proj = view_projection;
    frame_.camera_pos = camera_position;
    frame_.time = time;
}

void MeshRenderer::SetSubmeshIndex(uint32_t index) {
    SetSubmeshIndex(0, index);
}

uint32_t MeshRenderer::GetSubmeshIndex() const {
    return DefaultSlot().submesh_index;
}

void MeshRenderer::SetSubmeshIndex(size_t slot, uint32_t index) {
    EnsureSubmeshSlot(slot).submesh_index = index;
}

void MeshRenderer::SetInstanceBuffer(InstanceBufferHandle buffer,
                                     uint32_t instance_count) {
    SetSubmeshInstanceBuffer(0, buffer, instance_count);
}

InstanceBufferHandle MeshRenderer::GetInstanceBuffer() const {
    return DefaultSlot().instance_buffer;
}

uint32_t MeshRenderer::GetInstanceCount() const {
    return DefaultSlot().instance_count;
}

void MeshRenderer::ClearInstances() {
    ClearSubmeshInstances(0);
}

void MeshRenderer::SetSubmeshInstanceBuffer(
    size_t slot, InstanceBufferHandle buffer, uint32_t instance_count) {
    SubmeshSlot& submesh = EnsureSubmeshSlot(slot);
    submesh.instance_buffer = buffer;
    submesh.instance_count = instance_count;
}

void MeshRenderer::ClearSubmeshInstances(size_t slot) {
    SubmeshSlot& submesh = EnsureSubmeshSlot(slot);
    submesh.instance_buffer = INVALID_INSTANCE_BUFFER;
    submesh.instance_count = 1;
}

bool MeshRenderer::HasRenderableSubmesh() const {
    for (size_t slot = 0; slot < slots_.size(); ++slot) {
        const SubmeshSlot& submesh = slots_[slot];
        if (submesh.visible &&
            ResolveSlotMesh(submesh) != INVALID_MESH &&
            GetResolvedPipeline(slot) != INVALID_PIPELINE) {
            return true;
        }
    }
    return false;
}

DrawCall MeshRenderer::CreateDrawCall(const Transform& transform,
                                      LayerMask layer_mask,
                                      bool frustum_culling,
                                      size_t slot) const {
    DrawCall draw_call;
    const SubmeshSlot* submesh = GetSubmeshSlot(slot);
    if (!submesh) {
        return draw_call;
    }

    draw_call.pipeline = GetResolvedPipeline(slot);
    draw_call.mesh = ResolveSlotMesh(*submesh);
    draw_call.transform = transform;
    if (submesh->material) {
        draw_call.material = submesh->material->GetParameters();
        draw_call.material.MergeFrom(submesh->material_parameters);
    } else {
        draw_call.material = submesh->material_parameters;
    }
    draw_call.frame = frame_;
    draw_call.layer_mask = layer_mask;
    draw_call.frustum_culling = frustum_culling;
    draw_call.submesh_index = submesh->submesh_index;
    draw_call.instance_buffer = submesh->instance_buffer;
    draw_call.instance_count = submesh->instance_count;
    return draw_call;
}

void MeshRenderer::AppendDrawCalls(const Transform& transform,
                                   LayerMask layer_mask,
                                   bool frustum_culling,
                                   std::vector<DrawCall>* draws) const {
    if (!draws || !IsEnabled()) {
        return;
    }

    for (size_t slot = 0; slot < slots_.size(); ++slot) {
        const SubmeshSlot& submesh = slots_[slot];
        if (!submesh.visible ||
            ResolveSlotMesh(submesh) == INVALID_MESH ||
            GetResolvedPipeline(slot) == INVALID_PIPELINE) {
            continue;
        }
        draws->push_back(
            CreateDrawCall(transform, layer_mask, frustum_culling, slot));
    }
}

MeshRenderer::SubmeshSlot& MeshRenderer::EnsureSubmeshSlot(size_t index) {
    if (index >= slots_.size()) {
        slots_.resize(index + 1);
    }
    return slots_[index];
}

const MeshRenderer::SubmeshSlot& MeshRenderer::DefaultSlot() const {
    static const SubmeshSlot kDefaultSlot;
    return slots_.empty() ? kDefaultSlot : slots_.front();
}

MeshHandle MeshRenderer::ResolveSlotMesh(const SubmeshSlot& slot) const {
    return slot.mesh != INVALID_MESH ? slot.mesh : mesh_;
}

}  // namespace leisure
