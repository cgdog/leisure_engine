struct ParticleState {
    float4 position_age;
    float4 velocity_lifetime;
    float4 size_rotation;
    float4 start_color;
    float4 end_color;
};

struct InstanceData {
    float4x4 transform;
    float4 color;
};

struct GPUParticleParams {
    float4 emitter_position_radius;
    float4 emitter_extents_shape;
    float4 velocity_emission;
    float4 velocity_variance_seed;
    float4 acceleration_drag;
    float4 lifetime_start_size;
    float4 end_size_rotation;
    float4 angular_delta_time;
    float4 start_color;
    float4 end_color;
    float4 camera_position_spawn;
    float4 camera_up_frame;
    float4 cursor_capacity;
};

[[vk::binding(0, 0)]]
RWStructuredBuffer<ParticleState> gParticleStates : register(u0);

[[vk::binding(1, 0)]]
RWStructuredBuffer<InstanceData> gInstanceData : register(u1);

[[vk::binding(2, 0)]]
ConstantBuffer<GPUParticleParams> gParticleParams : register(b2);

uint Hash(uint value) {
    value ^= value >> 16;
    value *= 0x7feb352d;
    value ^= value >> 15;
    value *= 0x846ca68b;
    value ^= value >> 16;
    return value;
}

float Random01(inout uint state) {
    state = Hash(state);
    return float(state & 0x00ffffff) / 16777215.0;
}

float RandomRange(inout uint state, float min_value, float max_value) {
    return lerp(min_value, max_value, Random01(state));
}

float RandomSigned(inout uint state) {
    return Random01(state) * 2.0 - 1.0;
}

float3 SafeNormalize(float3 value, float3 fallback) {
    float len_sq = dot(value, value);
    if (len_sq <= 0.000001) {
        return fallback;
    }
    return value * rsqrt(len_sq);
}

ParticleState MakeDeadParticle() {
    ParticleState state;
    state.position_age = float4(0.0, 0.0, 0.0, 0.0);
    state.velocity_lifetime = float4(0.0, 0.0, 0.0, 0.0);
    state.size_rotation = float4(0.0, 0.0, 0.0, 0.0);
    state.start_color = float4(0.0, 0.0, 0.0, 0.0);
    state.end_color = float4(0.0, 0.0, 0.0, 0.0);
    return state;
}

InstanceData MakeDeadInstance() {
    InstanceData instance;
    instance.transform = float4x4(
        float4(0.0, 0.0, 0.0, 0.0),
        float4(0.0, 0.0, 0.0, 0.0),
        float4(0.0, 0.0, 0.0, 0.0),
        float4(0.0, 0.0, 0.0, 0.0));
    instance.color = float4(0.0, 0.0, 0.0, 0.0);
    return instance;
}

bool IsAlive(ParticleState state) {
    return state.velocity_lifetime.w > 0.0 &&
        state.position_age.w < state.velocity_lifetime.w;
}

bool IsInSpawnWindow(uint index, uint cursor, uint count, uint capacity) {
    if (count == 0 || capacity == 0) {
        return false;
    }
    if (count >= capacity) {
        return true;
    }

    uint end = cursor + count;
    if (end <= capacity) {
        return index >= cursor && index < end;
    }
    return index >= cursor || index < (end - capacity);
}

float3 RandomEmitterOffset(inout uint random_state) {
    uint shape = uint(gParticleParams.emitter_extents_shape.w + 0.5);
    if (shape == 1) {
        float radius = max(gParticleParams.emitter_position_radius.w, 0.0);
        if (radius <= 0.0) {
            return float3(0.0, 0.0, 0.0);
        }

        float z = RandomSigned(random_state);
        float angle = Random01(random_state) * 6.28318530718;
        float ring = sqrt(max(0.0, 1.0 - z * z));
        float3 direction = float3(cos(angle) * ring, z, sin(angle) * ring);
        float distance = pow(Random01(random_state), 0.3333333333) * radius;
        return direction * distance;
    }
    if (shape == 2) {
        float3 extents = max(
            gParticleParams.emitter_extents_shape.xyz,
            float3(0.0, 0.0, 0.0));
        return float3(
            RandomSigned(random_state) * extents.x,
            RandomSigned(random_state) * extents.y,
            RandomSigned(random_state) * extents.z);
    }
    return float3(0.0, 0.0, 0.0);
}

ParticleState SpawnParticle(uint index) {
    uint seed = uint(gParticleParams.velocity_variance_seed.w);
    uint frame_index = uint(gParticleParams.camera_up_frame.w + 0.5);
    uint time_ticks = uint(gParticleParams.angular_delta_time.w * 1000.0);
    uint random_state = Hash(seed ^ (index * 747796405u) ^
                             (frame_index * 2891336453u) ^ time_ticks);

    ParticleState state;
    float3 offset = RandomEmitterOffset(random_state);
    float3 velocity_variance = gParticleParams.velocity_variance_seed.xyz;
    state.position_age =
        float4(gParticleParams.emitter_position_radius.xyz + offset, 0.0);
    state.velocity_lifetime = float4(
        gParticleParams.velocity_emission.xyz +
            float3(
                RandomSigned(random_state) * velocity_variance.x,
                RandomSigned(random_state) * velocity_variance.y,
                RandomSigned(random_state) * velocity_variance.z),
        max(RandomRange(
                random_state, gParticleParams.lifetime_start_size.x,
                gParticleParams.lifetime_start_size.y),
            0.001));
    state.size_rotation = float4(
        RandomRange(
            random_state, gParticleParams.lifetime_start_size.z,
            gParticleParams.lifetime_start_size.w),
        RandomRange(
            random_state, gParticleParams.end_size_rotation.x,
            gParticleParams.end_size_rotation.y),
        RandomRange(
            random_state, gParticleParams.end_size_rotation.z,
            gParticleParams.end_size_rotation.w),
        RandomRange(
            random_state, gParticleParams.angular_delta_time.x,
            gParticleParams.angular_delta_time.y));
    state.start_color = gParticleParams.start_color;
    state.end_color = gParticleParams.end_color;
    return state;
}

ParticleState IntegrateParticle(ParticleState state) {
    float delta_time = max(gParticleParams.angular_delta_time.z, 0.0);
    if (!IsAlive(state) || delta_time <= 0.0) {
        return state;
    }

    float lifetime = max(state.velocity_lifetime.w, 0.001);
    float age = state.position_age.w + delta_time;
    if (age >= lifetime) {
        return MakeDeadParticle();
    }

    float3 velocity = state.velocity_lifetime.xyz +
        gParticleParams.acceleration_drag.xyz * delta_time;
    float drag = max(gParticleParams.acceleration_drag.w, 0.0);
    velocity *= exp(-drag * delta_time);

    state.position_age.xyz += velocity * delta_time;
    state.position_age.w = age;
    state.velocity_lifetime.xyz = velocity;
    state.size_rotation.z += state.size_rotation.w * delta_time;
    return state;
}

InstanceData BuildInstance(ParticleState state) {
    if (!IsAlive(state)) {
        return MakeDeadInstance();
    }

    float lifetime = max(state.velocity_lifetime.w, 0.001);
    float normalized_age = saturate(state.position_age.w / lifetime);
    float size = max(lerp(
        state.size_rotation.x, state.size_rotation.y, normalized_age), 0.0);
    if (size <= 0.0) {
        return MakeDeadInstance();
    }

    float3 position = state.position_age.xyz;
    float3 camera_position = gParticleParams.camera_position_spawn.xyz;
    float3 camera_up = SafeNormalize(
        gParticleParams.camera_up_frame.xyz, float3(0.0, 1.0, 0.0));
    float3 forward = SafeNormalize(
        camera_position - position, float3(0.0, 0.0, 1.0));
    float3 right = cross(camera_up, forward);
    if (dot(right, right) <= 0.000001) {
        right = cross(float3(0.0, 1.0, 0.0), forward);
    }
    if (dot(right, right) <= 0.000001) {
        right = cross(float3(1.0, 0.0, 0.0), forward);
    }
    right = SafeNormalize(right, float3(1.0, 0.0, 0.0));
    float3 up = SafeNormalize(cross(forward, right), float3(0.0, 1.0, 0.0));

    float c = cos(state.size_rotation.z);
    float s = sin(state.size_rotation.z);
    float3 rotated_right = right * c + up * s;
    float3 rotated_up = -right * s + up * c;

    InstanceData instance;
    instance.transform = float4x4(
        float4(rotated_right.x * size, rotated_up.x * size,
               forward.x * size, position.x),
        float4(rotated_right.y * size, rotated_up.y * size,
               forward.y * size, position.y),
        float4(rotated_right.z * size, rotated_up.z * size,
               forward.z * size, position.z),
        float4(0.0, 0.0, 0.0, 1.0));
    instance.color = lerp(
        state.start_color, state.end_color, normalized_age);
    return instance;
}

[numthreads(64, 1, 1)]
[shader("compute")]
void main(uint3 thread_id : SV_DispatchThreadID) {
    uint capacity = uint(gParticleParams.cursor_capacity.y + 0.5);
    uint index = thread_id.x;
    if (index >= capacity) {
        return;
    }

    ParticleState state = gParticleStates[index];
    if (gParticleParams.cursor_capacity.z > 0.5) {
        state = MakeDeadParticle();
    }

    state = IntegrateParticle(state);

    uint spawn_count = uint(gParticleParams.camera_position_spawn.w + 0.5);
    uint spawn_cursor = uint(gParticleParams.cursor_capacity.x + 0.5);
    if (!IsAlive(state) &&
        IsInSpawnWindow(index, spawn_cursor, spawn_count, capacity)) {
        state = SpawnParticle(index);
    }

    gParticleStates[index] = state;
    gInstanceData[index] = BuildInstance(state);
}
