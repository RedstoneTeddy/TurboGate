#version 430 core

in vec2 vLocalPx;
flat in vec2 vHalfSizePx;
flat in float vRadiusPx;
flat in float vBorderPx;
flat in vec4 vFillColor;
flat in vec4 vBorderColor;
out vec4 FragColor;

void main() {
    // Distance to the edge of a rectangle with round corners, negative = inside
    vec2 corner = abs(vLocalPx) - vHalfSizePx + vRadiusPx;
    float distance_px = length(max(corner, 0.0)) + min(max(corner.x, corner.y), 0.0) - vRadiusPx;

    float inside = clamp(0.5 - distance_px, 0.0, 1.0);
    float border = clamp(0.5 + distance_px + vBorderPx, 0.0, 1.0);
    vec4 color = mix(vFillColor, vBorderColor, border);
    FragColor = vec4(color.rgb, color.a * inside);
}
