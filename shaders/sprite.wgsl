// Instanced sprites: one quad per instance through the camera, its texture tinted and
// premultiplied, for BlendMode::Premultiplied.
#include "common.wgsl"

@group(0) @binding(0) var<uniform> camera: Camera;
@group(1) @binding(0) var image: texture_2d<f32>;
@group(1) @binding(1) var image_sampler: sampler;

struct Instance {
    @location(0) center: vec2f,
    @location(1) size: vec2f,
    @location(2) rotation: vec2f, // cosine, sine
    @location(3) uv_rect: vec4f,  // u0, v0, u1, v1
    @location(4) color: vec4f,    // premultiplied
};

struct VertexOutput {
    @builtin(position) position: vec4f,
    @location(0) uv: vec2f,
    @location(1) color: vec4f,
};

@vertex
fn vs_main(@builtin(vertex_index) vertex_index: u32, instance: Instance) -> VertexOutput {
    // two triangles over the unit square, y down; a var so it can be indexed at run time
    var corners = array<vec2f, 6>(
        vec2f(-0.5, -0.5), vec2f(0.5, -0.5), vec2f(0.5, 0.5),
        vec2f(-0.5, -0.5), vec2f(0.5, 0.5), vec2f(-0.5, 0.5),
    );
    let corner = corners[vertex_index];
    let local = corner * instance.size;
    let cosine = instance.rotation.x;
    let sine = instance.rotation.y;
    let world = instance.center + vec2f(local.x * cosine - local.y * sine,
                                        local.x * sine + local.y * cosine);
    var output: VertexOutput;
    output.position = camera.view_projection * vec4f(world, 0.0, 1.0);
    output.uv = mix(instance.uv_rect.xy, instance.uv_rect.zw, corner + vec2f(0.5));
    output.color = instance.color;
    return output;
}

@fragment
fn fs_main(input: VertexOutput) -> @location(0) vec4f {
    let texel = textureSample(image, image_sampler, input.uv); // straight alpha, as PNGs decode
    return vec4f(texel.rgb * texel.a, texel.a) * input.color;
}
