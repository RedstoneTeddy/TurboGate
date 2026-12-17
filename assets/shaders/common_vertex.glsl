#version 430 core

// The start of every vertex shader. render::Shader puts it in front of the other file.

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
