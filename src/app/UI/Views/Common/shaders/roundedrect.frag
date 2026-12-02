#version 440

layout(location = 0) in vec2 local;
layout(location = 1) in vec4 parameters;
layout(location = 2) in vec4 fill;
layout(location = 3) in vec4 pen;
layout(location = 0) out vec4 fragColor;

layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
} ubuf;

// Intersect the pixel with the straight edges exactly. Only a corner needs
// integration: each strip contributes its intersection with the circular arc.
float coverage(vec2 point, vec2 halfSize, float radius) {
    if (min(halfSize.x, halfSize.y) <= 0.0)
        return 0.0;
    vec2 p = abs(point);
    vec2 lo = max(p - 0.5, -halfSize);
    vec2 hi = min(p + 0.5, halfSize);
    vec2 span = max(hi - lo, vec2(0.0));
    vec2 center = halfSize - radius;
    if (radius <= 0.0 || hi.x <= center.x || hi.y <= center.y)
        return span.x * span.y;
    float strip = span.x * 0.25;
    float area = 0.0;
    for (int i = 0; i < 4; ++i) {
        float x = lo.x + (float(i) + 0.5) * strip;
        float dx = max(abs(x) - center.x, 0.0);
        float y = center.y + sqrt(max(0.0, radius * radius - dx * dx));
        area += max(0.0, min(hi.y, y) - max(lo.y, -y));
    }
    return area * strip;
}

void main() {
    float fillCoverage = coverage(local, parameters.xy, parameters.z);
    float outer = coverage(local, parameters.xy + parameters.w, parameters.z + parameters.w);
    float inner = coverage(local, parameters.xy - parameters.w, max(parameters.z - parameters.w, 0.0));
    float strokeCoverage = clamp(outer - inner, 0.0, 1.0);
    vec4 stroke = pen * strokeCoverage;
    fragColor = (stroke + fill * fillCoverage * (1.0 - stroke.a)) * ubuf.qt_Opacity;
}
