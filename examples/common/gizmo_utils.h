#pragma once

#include <algorithm>
#include <cmath>
#include <memory>
#include <string>
#include <vector>

#include <leisure/math/math.h>

#include "leisure/scene/scene.h"

namespace leisure::example {

inline constexpr float kPi = 3.14159265358979323846f;

inline Material MakeGizmoMaterial(const Vec4& color) {
    Material material;
    material.SetVector4("baseColorFactor", color);
    return material;
}

inline GraphicsPipelineDesc MakeGizmoPipelineDesc(
    ShaderHandle vertex_shader, ShaderHandle fragment_shader,
    uint32_t color_format = Format::B8G8R8A8_SRGB) {
    GraphicsPipelineDesc desc;
    desc.vertex_shader = vertex_shader;
    desc.fragment_shader = fragment_shader;
    desc.topology = Topology::LineList;
    desc.cull_mode = CullMode::None;
    desc.color_attachment_format = color_format;
    desc.depth_test_enable = true;
    desc.depth_write_enable = false;
    desc.blend_enable = true;
    return desc;
}

inline Quat LookAtDirection(const Vec3& direction) {
    const Vec3 forward =
        Length(direction) > 0.0001f ?
            Normalize(direction) : Vec3(0.0f, 0.0f, -1.0f);
    const Vec3 up =
        std::abs(Dot(forward, Vec3(0.0f, 1.0f, 0.0f))) > 0.98f ?
            Vec3(1.0f, 0.0f, 0.0f) : Vec3(0.0f, 1.0f, 0.0f);
    return QuatLookAtRH(forward, up);
}

inline void AddLine(MeshData* mesh, const Vec3& a, const Vec3& b,
                    const Vec3& color = Vec3(1.0f)) {
    Vertex first{};
    first.position = a;
    first.color = color;
    first.normal = Vec3(0.0f, 1.0f, 0.0f);
    Vertex second = first;
    second.position = b;
    mesh->vertices.push_back(first);
    mesh->vertices.push_back(second);
}

inline MeshData MakeLineBox(const Vec3& color = Vec3(1.0f)) {
    MeshData mesh;
    const Vec3 c[8] = {
        {-0.5f, -0.5f, -0.5f}, {0.5f, -0.5f, -0.5f},
        {0.5f, 0.5f, -0.5f},   {-0.5f, 0.5f, -0.5f},
        {-0.5f, -0.5f, 0.5f},  {0.5f, -0.5f, 0.5f},
        {0.5f, 0.5f, 0.5f},    {-0.5f, 0.5f, 0.5f},
    };
    constexpr int edges[12][2] = {
        {0, 1}, {1, 2}, {2, 3}, {3, 0},
        {4, 5}, {5, 6}, {6, 7}, {7, 4},
        {0, 4}, {1, 5}, {2, 6}, {3, 7},
    };
    for (const auto& edge : edges) {
        AddLine(&mesh, c[edge[0]], c[edge[1]], color);
    }
    return mesh;
}

inline MeshData MakeCircleLines(
    const Vec3& color = Vec3(1.0f), int segments = 64,
    float radius = 1.0f) {
    MeshData mesh;
    segments = std::max(8, segments);
    for (int i = 0; i < segments; ++i) {
        const float a0 = 2.0f * kPi * static_cast<float>(i) /
                         static_cast<float>(segments);
        const float a1 = 2.0f * kPi * static_cast<float>(i + 1) /
                         static_cast<float>(segments);
        AddLine(&mesh,
                Vec3(std::cos(a0) * radius, std::sin(a0) * radius, 0.0f),
                Vec3(std::cos(a1) * radius, std::sin(a1) * radius, 0.0f),
                color);
    }
    return mesh;
}

inline MeshData MakeSphereLines(
    const Vec3& color = Vec3(1.0f), int segments = 64) {
    MeshData mesh;
    segments = std::max(8, segments);
    for (int i = 0; i < segments; ++i) {
        const float a0 = 2.0f * kPi * static_cast<float>(i) /
                         static_cast<float>(segments);
        const float a1 = 2.0f * kPi * static_cast<float>(i + 1) /
                         static_cast<float>(segments);
        const Vec2 p0(std::cos(a0), std::sin(a0));
        const Vec2 p1(std::cos(a1), std::sin(a1));
        AddLine(&mesh, Vec3(p0.x, p0.y, 0.0f),
                Vec3(p1.x, p1.y, 0.0f), color);
        AddLine(&mesh, Vec3(p0.x, 0.0f, p0.y),
                Vec3(p1.x, 0.0f, p1.y), color);
        AddLine(&mesh, Vec3(0.0f, p0.x, p0.y),
                Vec3(0.0f, p1.x, p1.y), color);
    }
    return mesh;
}

inline MeshData MakeConeLines(
    const Vec3& color = Vec3(1.0f), int segments = 64) {
    MeshData mesh;
    segments = std::max(8, segments);
    const Vec3 apex(0.0f);
    AddLine(&mesh, apex, Vec3(0.0f, 0.0f, -1.0f), color * 0.75f);
    for (int i = 0; i < segments; ++i) {
        const float a0 = 2.0f * kPi * static_cast<float>(i) /
                         static_cast<float>(segments);
        const float a1 = 2.0f * kPi * static_cast<float>(i + 1) /
                         static_cast<float>(segments);
        const Vec3 p0(std::cos(a0), std::sin(a0), -1.0f);
        const Vec3 p1(std::cos(a1), std::sin(a1), -1.0f);
        AddLine(&mesh, p0, p1, color);
        if (i % std::max(1, segments / 8) == 0) {
            AddLine(&mesh, apex, p0, color);
        }
    }
    return mesh;
}

inline MeshData MakeRectangleRangeLines(
    const Vec3& color = Vec3(1.0f)) {
    MeshData mesh;
    const Vec3 near_corners[4] = {
        {-0.5f, -0.5f, 0.0f},
        {0.5f, -0.5f, 0.0f},
        {0.5f, 0.5f, 0.0f},
        {-0.5f, 0.5f, 0.0f},
    };
    const Vec3 far_corners[4] = {
        {-0.5f, -0.5f, -1.0f},
        {0.5f, -0.5f, -1.0f},
        {0.5f, 0.5f, -1.0f},
        {-0.5f, 0.5f, -1.0f},
    };
    for (int i = 0; i < 4; ++i) {
        AddLine(&mesh, near_corners[i], near_corners[(i + 1) % 4], color);
        AddLine(&mesh, far_corners[i], far_corners[(i + 1) % 4],
                color * 0.75f);
        AddLine(&mesh, near_corners[i], far_corners[i], color * 0.75f);
    }
    AddLine(&mesh, near_corners[0], near_corners[2], color * 0.55f);
    AddLine(&mesh, near_corners[1], near_corners[3], color * 0.55f);
    AddLine(&mesh, Vec3(0.0f), Vec3(0.0f, 0.0f, -1.0f),
            color * 0.75f);
    return mesh;
}

inline MeshData MakeCircleRangeLines(
    const Vec3& color = Vec3(1.0f), int segments = 64) {
    MeshData mesh;
    segments = std::max(8, segments);
    for (int i = 0; i < segments; ++i) {
        const float a0 = 2.0f * kPi * static_cast<float>(i) /
                         static_cast<float>(segments);
        const float a1 = 2.0f * kPi * static_cast<float>(i + 1) /
                         static_cast<float>(segments);
        const Vec3 near0(std::cos(a0), std::sin(a0), 0.0f);
        const Vec3 near1(std::cos(a1), std::sin(a1), 0.0f);
        const Vec3 far0(std::cos(a0), std::sin(a0), -1.0f);
        const Vec3 far1(std::cos(a1), std::sin(a1), -1.0f);
        AddLine(&mesh, near0, near1, color);
        AddLine(&mesh, far0, far1, color * 0.75f);
        if (i % std::max(1, segments / 8) == 0) {
            AddLine(&mesh, near0, far0, color * 0.75f);
        }
    }
    AddLine(&mesh, Vec3(0.0f), Vec3(0.0f, 0.0f, -1.0f),
            color * 0.75f);
    return mesh;
}

inline void AddRectangleOutline(MeshData* mesh, float half_width,
                                float half_height, float z,
                                const Vec3& color) {
    const Vec3 corners[4] = {
        {-half_width, -half_height, z},
        {half_width, -half_height, z},
        {half_width, half_height, z},
        {-half_width, half_height, z},
    };
    for (int i = 0; i < 4; ++i) {
        AddLine(mesh, corners[i], corners[(i + 1) % 4], color);
    }
}

inline MeshData MakeRectangleAreaInfluenceLines(
    float width, float height, float range,
    const Vec3& color = Vec3(1.0f)) {
    MeshData mesh;
    width = std::max(width, 0.01f);
    height = std::max(height, 0.01f);
    range = std::max(range, 0.01f);

    constexpr float kAreaGuideSpread = 0.5f;
    const float near_half_width = width * 0.5f;
    const float near_half_height = height * 0.5f;
    const float far_half_width = near_half_width + range * kAreaGuideSpread;
    const float far_half_height = near_half_height + range * kAreaGuideSpread;
    const Vec3 near_corners[4] = {
        {-near_half_width, -near_half_height, 0.0f},
        {near_half_width, -near_half_height, 0.0f},
        {near_half_width, near_half_height, 0.0f},
        {-near_half_width, near_half_height, 0.0f},
    };
    const Vec3 far_corners[4] = {
        {-far_half_width, -far_half_height, -range},
        {far_half_width, -far_half_height, -range},
        {far_half_width, far_half_height, -range},
        {-far_half_width, far_half_height, -range},
    };

    AddRectangleOutline(&mesh, near_half_width, near_half_height, 0.0f,
                        color);
    AddRectangleOutline(&mesh, far_half_width, far_half_height, -range,
                        color * 0.75f);
    for (int i = 0; i < 4; ++i) {
        AddLine(&mesh, near_corners[i], far_corners[i], color * 0.65f);
    }
    AddLine(&mesh, Vec3(0.0f), Vec3(0.0f, 0.0f, -range),
            color * 0.75f);
    return mesh;
}

inline MeshData MakeCircleAreaInfluenceLines(
    float radius, float range, const Vec3& color = Vec3(1.0f),
    int segments = 64) {
    MeshData mesh;
    radius = std::max(radius, 0.01f);
    range = std::max(range, 0.01f);
    segments = std::max(8, segments);
    const int connector_step = std::max(1, segments / 8);
    constexpr float kAreaGuideSpread = 0.5f;
    const float far_radius = radius + range * kAreaGuideSpread;

    for (int i = 0; i < segments; ++i) {
        const float a0 = 2.0f * kPi * static_cast<float>(i) /
                         static_cast<float>(segments);
        const float a1 = 2.0f * kPi * static_cast<float>(i + 1) /
                         static_cast<float>(segments);
        const Vec3 near0(
            std::cos(a0) * radius, std::sin(a0) * radius, 0.0f);
        const Vec3 near1(
            std::cos(a1) * radius, std::sin(a1) * radius, 0.0f);
        const Vec3 far0(
            std::cos(a0) * far_radius, std::sin(a0) * far_radius, -range);
        const Vec3 far1(
            std::cos(a1) * far_radius, std::sin(a1) * far_radius, -range);
        AddLine(&mesh, near0, near1, color);
        AddLine(&mesh, far0, far1, color * 0.75f);
        if (i % connector_step == 0) {
            AddLine(&mesh, near0, far0, color * 0.65f);
        }
    }
    AddLine(&mesh, Vec3(0.0f), Vec3(0.0f, 0.0f, -range),
            color * 0.75f);
    return mesh;
}

inline MeshData MakeRectangleLines(const Vec3& color = Vec3(1.0f)) {
    MeshData mesh;
    const Vec3 a(-0.5f, -0.5f, 0.0f);
    const Vec3 b(0.5f, -0.5f, 0.0f);
    const Vec3 c(0.5f, 0.5f, 0.0f);
    const Vec3 d(-0.5f, 0.5f, 0.0f);
    AddLine(&mesh, a, b, color);
    AddLine(&mesh, b, c, color);
    AddLine(&mesh, c, d, color);
    AddLine(&mesh, d, a, color);
    AddLine(&mesh, a, c, color * 0.7f);
    AddLine(&mesh, b, d, color * 0.7f);
    return mesh;
}

inline MeshData MakeFrustumLines(float vertical_fov_radians, float aspect,
                                 float near_plane, float far_plane,
                                 const Vec3& color = Vec3(1.0f)) {
    MeshData mesh;
    const float near_height = std::tan(vertical_fov_radians * 0.5f) * near_plane;
    const float near_width = near_height * aspect;
    const float far_height = std::tan(vertical_fov_radians * 0.5f) * far_plane;
    const float far_width = far_height * aspect;
    const Vec3 n[4] = {
        {-near_width, -near_height, -near_plane},
        {near_width, -near_height, -near_plane},
        {near_width, near_height, -near_plane},
        {-near_width, near_height, -near_plane},
    };
    const Vec3 f[4] = {
        {-far_width, -far_height, -far_plane},
        {far_width, -far_height, -far_plane},
        {far_width, far_height, -far_plane},
        {-far_width, far_height, -far_plane},
    };
    for (int i = 0; i < 4; ++i) {
        AddLine(&mesh, n[i], n[(i + 1) % 4], color);
        AddLine(&mesh, f[i], f[(i + 1) % 4], color);
        AddLine(&mesh, n[i], f[i], color);
    }

    const float body = near_plane * 0.35f;
    const Vec3 body_color = color * 0.8f;
    AddLine(&mesh, {-body, -body, body}, {body, -body, body}, body_color);
    AddLine(&mesh, {body, -body, body}, {body, body, body}, body_color);
    AddLine(&mesh, {body, body, body}, {-body, body, body}, body_color);
    AddLine(&mesh, {-body, body, body}, {-body, -body, body}, body_color);
    AddLine(&mesh, {0.0f, 0.0f, 0.0f}, n[0], color);
    AddLine(&mesh, {0.0f, 0.0f, 0.0f}, n[1], color);
    AddLine(&mesh, {0.0f, 0.0f, 0.0f}, n[2], color);
    AddLine(&mesh, {0.0f, 0.0f, 0.0f}, n[3], color);
    return mesh;
}

inline std::shared_ptr<SceneNode> CreateGizmoNode(
    Scene* scene, const std::string& name, MeshHandle mesh,
    const std::shared_ptr<MaterialPipeline>& pipeline, const Vec4& color,
    LayerMask layer_mask = kAllLayers) {
    auto node = scene->CreateNode(name);
    node->SetMesh(mesh);
    Material material = MakeGizmoMaterial(color);
    material.SetPipeline(pipeline);
    node->SetMaterial(material);
    node->SetLayerMask(layer_mask);
    node->SetFrustumCullingEnabled(false);
    return node;
}

}  // namespace leisure::example
