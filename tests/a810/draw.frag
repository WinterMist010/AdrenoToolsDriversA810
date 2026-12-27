#version 450

layout(set = 0, binding = 0) uniform Frame { vec4 tint; };
layout(set = 1, binding = 0, std430) readonly buffer Material { vec4 color; };
layout(location = 0) out vec4 result;

void main()
{
    result = tint + color;
}
