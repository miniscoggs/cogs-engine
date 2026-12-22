// Boxes: sprite.wgsl's instanced quads in a flat colour with rounded corners and an inner border,
// shaped by a signed distance to the outline and anti-aliased over one screen pixel.
#include "common.wgsl"

@group(0) @binding(0) var<uniform> camera: Camera;

struct Instance {
    @location(0) center: vec2f,
    @location(1) size: vec2f,
    @location(2) rotation: vec2f, // cosine, sine
    @location(4) color: vec4f,    // premultiplied
    @location(6) border_color: vec4f, // premultiplied
    @location(7) corner_radius: f32,
    @location(8) border_width: f32,
    @location(9) pixel_size: f32, // world units per screen pixel
};

struct VertexOutput {
    @builtin(position) position: vec4f,
    @location(0) local: vec2f, // world units from the centre, unrotated
    @location(1) @interpolate(flat) half_size: vec2f,
    @location(2) @interpolate(flat) color: vec4f,
    @location(3) @interpolate(flat) border_color: vec4f,
    @location(4) @interpolate(flat) shape: vec3f, // corner radius, border width, pixel size
};

@vertex
fn vs_main(@builtin(vertex_index) vertex_index: u32, instance: Instance) -> VertexOutput {
    var corners = array<vec2f, 6>(
        vec2f(-0.5, -0.5), vec2f(0.5, -0.5), vec2f(0.5, 0.5),
        vec2f(-0.5, -0.5), vec2f(0.5, 0.5), vec2f(-0.5, 0.5),
    );
    let size = abs(instance.size);
    // a pixel larger all round, to hold the outer half of the edge's fade
    let local = corners[vertex_index] * (size + vec2f(2.0 * instance.pixel_size));
    let cosine = instance.rotation.x;
    let sine = instance.rotation.y;
    let world = instance.center + vec2f(local.x * cosine - local.y * sine,
                                        local.x * sine + local.y * cosine);
    let half_size = size * 0.5;
    var output: VertexOutput;
    output.position = camera.view_projection * vec4f(world, 0.0, 1.0);
    output.local = local;
    output.half_size = half_size;
    output.color = instance.color;
    output.border_color = instance.border_color;
    output.shape = vec3f(clamp(instance.corner_radius, 0.0, min(half_size.x, half_size.y)),
                         instance.border_width, instance.pixel_size);
    return output;
}

// Distance to a rounded box centred on the origin, negative inside.
fn rounded_box_distance(point: vec2f, half_size: vec2f, radius: f32) -> f32 {
    let from_corner = abs(point) - half_size + vec2f(radius);
    return length(max(from_corner, vec2f(0.0))) + min(max(from_corner.x, from_corner.y), 0.0) -
           radius;
}

@fragment
fn fs_main(input: VertexOutput) -> @location(0) vec4f {
    let border_width = input.shape.y;
    let pixel_size = input.shape.z;
    let outline = rounded_box_distance(input.local, input.half_size, input.shape.x);
    // a box thinner than a pixel fades out instead of staying a pixel wide
    let thinness = min(2.0 * min(input.half_size.x, input.half_size.y) / pixel_size, 1.0);
    let coverage = clamp(0.5 - outline / pixel_size, 0.0, 1.0) * thinness;
    let in_border = clamp(0.5 + (outline + border_width) / pixel_size, 0.0, 1.0);
    let border = select(0.0, in_border, border_width > 0.0);
    return mix(input.color, input.border_color, border) * coverage;
}
