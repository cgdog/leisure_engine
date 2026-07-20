#include "leisure/scene/mesh_renderer.h"

#include <algorithm>

namespace leisure {

MeshRenderer::MeshRenderer() { slots_.resize(1); }

void MeshRenderer::SetSubmeshCount(size_t count) {
  slots_.resize(std::max<size_t>(1, count));
}

MeshRenderer::SubmeshSlot *MeshRenderer::GetSubmeshSlot(size_t index) {
  return index < slots_.size() ? &slots_[index] : nullptr;
}

const MeshRenderer::SubmeshSlot *
MeshRenderer::GetSubmeshSlot(size_t index) const {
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

void MeshRenderer::SetTexture(TextureHandle texture) {
  SetSubmeshTexture(0, texture);
}

TextureHandle MeshRenderer::GetTexture() const { return DefaultSlot().texture; }

void MeshRenderer::SetSubmeshTexture(size_t slot, TextureHandle texture) {
  SubmeshSlot &submesh = EnsureSubmeshSlot(slot);
  submesh.texture = texture;
  submesh.material_parameters.SetTexture(
      leisure::ParameterId::Literal("gTexture"), texture);
}

void MeshRenderer::SetMaterialHandle(MaterialHandle material) {
  SetSubmeshMaterialHandle(0, material);
}

MaterialHandle MeshRenderer::GetMaterialHandle() const {
  return DefaultSlot().material_handle;
}

void MeshRenderer::SetSubmeshMaterialHandle(size_t slot,
                                            MaterialHandle material) {
  SubmeshSlot &submesh = EnsureSubmeshSlot(slot);
  submesh.material_handle = material;
}

MaterialParameters *MeshRenderer::GetSubmeshMaterialOverrides(size_t slot) {
  SubmeshSlot *submesh = GetSubmeshSlot(slot);
  return submesh ? &submesh->material_parameters : nullptr;
}

const MaterialParameters *
MeshRenderer::GetSubmeshMaterialOverrides(size_t slot) const {
  const SubmeshSlot *submesh = GetSubmeshSlot(slot);
  return submesh ? &submesh->material_parameters : nullptr;
}

void MeshRenderer::SetLighting(const LightingParams &lighting) {
  lighting_ = lighting;
  for (SubmeshSlot &slot : slots_) {
    slot.material_parameters.SetVector3(
        leisure::ParameterId::Literal("lightDir"), lighting.light_dir);
    slot.material_parameters.SetVector3(
        leisure::ParameterId::Literal("lightColor"), lighting.light_color);
    slot.material_parameters.SetVector3(
        leisure::ParameterId::Literal("ambientColor"), lighting.ambient_color);
    slot.material_parameters.SetVector3(
        leisure::ParameterId::Literal("cameraPos"), lighting.camera_pos);
    slot.material_parameters.SetFloat(
        leisure::ParameterId::Literal("shininess"), lighting.shininess);
    slot.material_parameters.SetInt(leisure::ParameterId::Literal("useTexture"),
                                    lighting.use_texture);
  }
}

void MeshRenderer::SetViewProjection(const Mat4 &view_projection,
                                     const Vec3 &camera_position, float time) {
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

void MeshRenderer::SetCastsShadow(bool casts_shadow) {
  SetSubmeshCastsShadow(0, casts_shadow);
}

bool MeshRenderer::GetCastsShadow() const {
  return DefaultSlot().casts_shadow;
}

void MeshRenderer::SetSubmeshCastsShadow(size_t slot, bool casts_shadow) {
  EnsureSubmeshSlot(slot).casts_shadow = casts_shadow;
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

void MeshRenderer::ClearInstances() { ClearSubmeshInstances(0); }

void MeshRenderer::SetSubmeshInstanceBuffer(size_t slot,
                                            InstanceBufferHandle buffer,
                                            uint32_t instance_count) {
  SubmeshSlot &submesh = EnsureSubmeshSlot(slot);
  submesh.instance_buffer = buffer;
  submesh.instance_count = instance_count;
}

void MeshRenderer::ClearSubmeshInstances(size_t slot) {
  SubmeshSlot &submesh = EnsureSubmeshSlot(slot);
  submesh.instance_buffer = INVALID_INSTANCE_BUFFER;
  submesh.instance_count = 1;
}

bool MeshRenderer::HasRenderableSubmesh() const {
  for (size_t slot = 0; slot < slots_.size(); ++slot) {
    const SubmeshSlot &submesh = slots_[slot];
    if (submesh.visible && ResolveSlotMesh(submesh) != INVALID_MESH &&
        submesh.material_handle != INVALID_MATERIAL) {
      return true;
    }
  }
  return false;
}

DrawCall MeshRenderer::CreateDrawCall(const Transform &transform,
                                      LayerMask layer_mask,
                                      bool frustum_culling, size_t slot) const {
  DrawCall draw_call;
  const SubmeshSlot *submesh = GetSubmeshSlot(slot);
  if (!submesh) {
    return draw_call;
  }

  draw_call.material_handle = submesh->material_handle;
  draw_call.mesh = ResolveSlotMesh(*submesh);
  draw_call.model_matrix = transform.GetWorldMatrix();
  draw_call.material = submesh->material_parameters;
  draw_call.frame = frame_;
  draw_call.layer_mask = layer_mask;
  draw_call.frustum_culling = frustum_culling;
  draw_call.casts_shadow = submesh->casts_shadow;
  draw_call.submesh_index = submesh->submesh_index;
  draw_call.instance_buffer = submesh->instance_buffer;
  draw_call.instance_count = submesh->instance_count;
  return draw_call;
}

void MeshRenderer::AppendDrawCalls(const Transform &transform,
                                   LayerMask layer_mask, bool frustum_culling,
                                   std::vector<DrawCall> *draws) const {
  if (!draws || !IsEnabled()) {
    return;
  }

  for (size_t slot = 0; slot < slots_.size(); ++slot) {
    const SubmeshSlot &submesh = slots_[slot];
    if (!submesh.visible || ResolveSlotMesh(submesh) == INVALID_MESH ||
        submesh.material_handle == INVALID_MATERIAL) {
      continue;
    }
    draws->push_back(
        CreateDrawCall(transform, layer_mask, frustum_culling, slot));
  }
}

MeshRenderer::SubmeshSlot &MeshRenderer::EnsureSubmeshSlot(size_t index) {
  if (index >= slots_.size()) {
    slots_.resize(index + 1);
  }
  return slots_[index];
}

const MeshRenderer::SubmeshSlot &MeshRenderer::DefaultSlot() const {
  static const SubmeshSlot kDefaultSlot;
  return slots_.empty() ? kDefaultSlot : slots_.front();
}

MeshHandle MeshRenderer::ResolveSlotMesh(const SubmeshSlot &slot) const {
  return slot.mesh != INVALID_MESH ? slot.mesh : mesh_;
}

} // namespace leisure
