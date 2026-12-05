#version 440

layout(location = 0) in vec2 position;
layout(location = 1) in vec2 localPosition;
layout(location = 2) in vec4 shape;
layout(location = 3) in vec4 fillColor;
layout(location = 4) in vec4 penColor;

layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    vec4 corner;
} ubuf;

layout(location = 0) out vec2 local;
layout(location = 1) out vec4 parameters;
layout(location = 2) out vec4 fill;
layout(location = 3) out vec4 pen;

void main() {
    local = localPosition;
    parameters = shape;
    fill = fillColor;
    pen = penColor;
    gl_Position = ubuf.qt_Matrix * vec4(position, 0.0, 1.0);
}
