#version 440

layout(location = 0) in vec2 position;
layout(location = 1) in vec4 color;
layout(location = 2) in float coverage;

layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
} ubuf;

layout(location = 0) out vec4 vColor;
layout(location = 1) out float vCoverage;

void main() {
    vColor = color * ubuf.qt_Opacity;
    vCoverage = coverage;
    gl_Position = ubuf.qt_Matrix * vec4(position, 0.0, 1.0);
}
