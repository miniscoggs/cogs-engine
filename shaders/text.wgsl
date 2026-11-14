// MSDF glyphs: sprite.wgsl's instanced quads, but the texture is a multi-channel signed distance
// field (msdf-atlas-gen) whose median channel gives coverage, anti-aliased over one screen pixel
// at any scale.
#include "common.wgsl"

@group(0) @binding(0) var<uniform> camera: Camera;
@group(1) @binding(0) var atlas: texture_2d<f32>;
@group(1) @binding(1) var atlas_sampler: sampler;

struct Instance {
    @location(0) center: vec2f,
    @location(1) size: vec2f,
    @location(2) rotation: vec2f, // cosine, sine
    @location(3) uv_rect: vec4f,  // u0, v0, u1, v1
    @location(4) color: vec4f,    // premultiplied
    @location(5) distance_range: f32, // atlas texels from fully outside to fully inside
};

struct VertexOutput {
    @builtin(position) position: vec4f,
    @location(0) uv: vec2f,
    @location(1) color: vec4f,
    @location(2) distance_range: f32,
};

@vertex
fn vs_main(@builtin(vertex_index) vertex_index: u32, instance: Instance) -> VertexOutput {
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
    output.distance_range = instance.distance_range;
    return output;
}

fn median(red: f32, green: f32, blue: f32) -> f32 {
    return max(min(red, green), min(max(red, green), blue));
}

@fragment
fn fs_main(input: VertexOutput) -> @location(0) vec4f {
    let field = textureSample(atlas, atlas_sampler, input.uv);
    // the distance range in screen pixels: texels per uv times screen pixels per texel
    let unit_range = vec2f(input.distance_range) / vec2f(textureDimensions(atlas, 0));
    let screen_texel_size = vec2f(1.0) / fwidth(input.uv);
    let screen_range = max(0.5 * dot(unit_range, screen_texel_size), 1.0);
    let signed_distance = median(field.r, field.g, field.b) - 0.5; // 0 on the outline
    let coverage = clamp(signed_distance * screen_range + 0.5, 0.0, 1.0);
    return input.color * coverage;
}
