#version 450

// Each instance covers one 2x2 cell of a 64x64 attachment.
void main()
{
    const ivec2 corner[4] = ivec2[](ivec2(0, 0), ivec2(1, 0), ivec2(1, 1), ivec2(0, 1));
    ivec2 cell = ivec2(gl_InstanceIndex % 32, gl_InstanceIndex / 32);
    gl_Position = vec4(vec2(cell + corner[gl_VertexIndex]) / 16.0 - 1.0, 0.0, 1.0);
}
