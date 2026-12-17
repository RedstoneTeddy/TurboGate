// Uses common_vertex.glsl

layout(location = 0) in vec2 aPos;
layout(location = 1) in vec2 aSize;
layout(location = 2) in float aCornerRadius;
layout(location = 3) in float aBorderWidth;
layout(location = 4) in vec4 aFillColor;
layout(location = 5) in vec4 aBorderColor;
layout(location = 6) in uint aSignal;

out vec2 vLocalPx; // Position relative to the middle of the shape
flat out vec2 vHalfSizePx;
flat out float vRadiusPx;
flat out float vBorderPx;
flat out vec4 vFillColor;
flat out vec4 vBorderColor;

void main() {
    vHalfSizePx = aSize * uZoom * 0.5;
    vRadiusPx = aCornerRadius * uZoom;
    vBorderPx = aBorderWidth * uZoom;
    vFillColor = Get_color(aFillColor, aSignal);
    vBorderColor = Get_color(aBorderColor, aSignal);
    vLocalPx = (Get_corner() * 2.0 - 1.0) * (vHalfSizePx + 1.0); // 1 pixel more for smooth edges
    gl_Position = Grid_to_screen(aPos + aSize * 0.5 + vLocalPx / uZoom);
}
