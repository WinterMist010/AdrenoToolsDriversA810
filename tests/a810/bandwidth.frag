#version 450
layout(push_constant) uniform Pattern { uint seed; uint maskRGB; };
layout(location = 0) out vec4 result;
void main()
{
    uvec2 pos = uvec2(gl_FragCoord.xy);
    uint value = (pos.x + 4096u * pos.y + seed) * 2654435761u;
    value ^= value >> 16;
    result = unpackUnorm4x8((value & maskRGB) | 0xff000000u);
}
