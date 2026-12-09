#version 440

layout(location = 0) in vec2 v_texCoord;
layout(location = 0) out vec4 fragColor;

layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
};

layout(binding = 1) uniform sampler2D yTex;
layout(binding = 2) uniform sampler2D uvTex;

void main()
{
    float y = texture(yTex, v_texCoord).r;
    vec2 uv = texture(uvTex, v_texCoord).rg - vec2(0.5, 0.5);
    float yy = 1.16438356 * max(0.0, y - 0.0627451);
    float r = yy + 1.59602678 * uv.y;
    float g = yy - 0.39176229 * uv.x - 0.81296765 * uv.y;
    float b = yy + 2.01723214 * uv.x;
    fragColor = vec4(clamp(vec3(r, g, b), 0.0, 1.0) * qt_Opacity, qt_Opacity);
}
