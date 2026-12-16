#version 430 core

// All positions are in grid units. These say which part of the circuit is visible.
uniform vec2 uCenter;       // The grid position in the middle of the canvas
uniform float uZoom;        // Pixels per grid unit
uniform vec2 uCanvasSize;   // In pixels

// The 4 corners of a quad: (0, 0), (1, 0), (0, 1), (1, 1)
vec2 Get_corner() {
    return vec2(gl_VertexID % 2, gl_VertexID / 2);
}

vec4 Grid_to_screen(vec2 pos) {
    vec2 screen = (pos - uCenter) * uZoom / (uCanvasSize * 0.5);
    return vec4(screen.x, -screen.y, 0.0, 1.0); // In the circuit y goes down, in OpenGL it goes up
}

layout(location = 0) in vec2 aPos;
layout(location = 1) in vec2 aSize;
layout(location = 2) in float aCornerRadius;
layout(location = 3) in float aBorderWidth;
layout(location = 4) in vec4 aFillColor;
layout(location = 5) in vec4 aBorderColor;
layout(location = 6) in uint aSignal;

// The current color of every signal, if the simulation runs
layout(std430, binding = 0) readonly buffer SignalColors {
    uint uSignalColors[];
};
uniform int uSignalCount; // 0 = no simulation

vec4 Get_color(vec4 normal_color, uint signal) {
    if (signal == 0u || signal > uint(uSignalCount)) {
        return normal_color;
    }
    return unpackUnorm4x8(uSignalColors[signal - 1u]);
}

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
