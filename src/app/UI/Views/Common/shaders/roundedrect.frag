#version 440

layout(location = 0) in vec2 local;
layout(location = 1) in vec4 parameters;
layout(location = 2) in vec4 fill;
layout(location = 3) in vec4 pen;
layout(location = 0) out vec4 fragColor;
layout(binding = 1) uniform sampler2D cornerCoverage;

layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    vec4 corner;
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

// EditorRoundedRect supplies the clamped radius and half of the centered pen.
// The lookup table and the integral both return (fill, border) coverage.
vec2 outlineCoverage(vec2 halfSize, float radius, float halfPen) {
    vec2 center = halfSize - radius;
    vec2 relative = abs(local) - center;
    if (ubuf.corner.z > 0.0 && all(lessThan(abs(vec2(radius, halfPen) - ubuf.corner.xy), vec2(0.0001)))
            && all(greaterThan(center, vec2(0.5)))
            && all(greaterThan(relative, vec2(-0.5)))) {
        vec2 uv = ((relative + vec2(1.0)) * ubuf.corner.z + vec2(0.5)) * ubuf.corner.w;
        return texture(cornerCoverage, uv).rg;
    }
    float body = coverage(local, halfSize, radius);
    if (halfPen <= 0.0)
        return vec2(body, 0.0);
    float outer = coverage(local, halfSize + halfPen, radius + halfPen);
    float inner = coverage(local, halfSize - halfPen, max(radius - halfPen, 0.0));
    return vec2(body, clamp(outer - inner, 0.0, 1.0));
}

void main() {
    vec2 mask = outlineCoverage(parameters.xy, parameters.z, parameters.w);
    vec4 stroke = pen * mask.g;
    fragColor = (stroke + fill * mask.r * (1.0 - stroke.a)) * ubuf.qt_Opacity;
}
