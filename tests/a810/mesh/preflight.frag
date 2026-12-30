#version 460
layout(location=0) flat in uint group_code;
layout(location=0) out vec4 color;
void main()
{
    uint code = group_code;
    color = vec4(float(code & 255u), float((code >> 8) & 255u),
                 float((code >> 16) & 255u), 255.0) / 255.0;
}
