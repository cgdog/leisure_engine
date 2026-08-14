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
  if (mesh_ == INVALID_MESH || !IsEnabled()) {
    return false;
  }
  for (size_t slot = 0; slot < slots_.size(); ++slot) {
    const SubmeshSlot &submesh = slots_[slot];
    if (submesh.visible && submesh.material_handle != INVALID_MATERIAL) {
      return true;
    }
  }
  return false;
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

} // namespace leisure
