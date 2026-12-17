// Uses common_vertex.glsl

layout(location = 0) in vec2 aStart;
layout(location = 1) in vec2 aEnd;
layout(location = 2) in float aThickness;
layout(location = 3) in vec4 aColor;
layout(location = 4) in uint aSignal;
layout(location = 5) in vec4 aStripeColor;

out vec2 vLocalPx;            // Position relative to the middle of the line
flat out vec2 vHalfSizePx;
out vec4 vColor;
flat out vec4 vStripeColor;
out vec2 vGridPos;

void main() {
    vec2 delta = aEnd - aStart;
    float line_length = length(delta);
    vec2 along = line_length > 0.0 ? delta / line_length : vec2(1.0, 0.0);
    vec2 across = vec2(-along.y, along.x);

    // Never thinner than 1 pixel. Instead the line gets more transparent.
    float thickness_px = aThickness * uZoom;
    vec4 color = Get_color(aColor, aSignal);
    vColor = vec4(color.rgb, color.a * clamp(thickness_px, 0.15, 1.0));
    thickness_px = max(thickness_px, 1.0);

    // A bit longer on both ends, so corners are closed
    vHalfSizePx = vec2(line_length * uZoom + thickness_px, thickness_px) * 0.5;
    vLocalPx = (Get_corner() * 2.0 - 1.0) * (vHalfSizePx + 1.0); // 1 pixel more for smooth edges
    vec2 pos = (aStart + aEnd) * 0.5 + (along * vLocalPx.x + across * vLocalPx.y) / uZoom;
    vStripeColor = aStripeColor;
    vGridPos = pos;
    gl_Position = Grid_to_screen(pos);
}
