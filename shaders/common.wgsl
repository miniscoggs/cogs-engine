// Shared by every Cogs shader that includes it.

// The camera, bound at group 0, binding 0 by the shaders that use it.
struct Camera {
    view_projection: mat4x4f, // world to clip space, column-major
};
