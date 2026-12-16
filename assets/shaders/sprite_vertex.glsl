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
layout(location = 2) in uint aSprite;
layout(location = 3) in uint aRotation; // 0 = right, 1 = down, 2 = left, 3 = up

out vec2 vTexCoords;
flat out uint vSprite;

void main() {
    vec2 corner = Get_corner();
    gl_Position = Grid_to_screen(aPos + corner * aSize);
    vSprite = aSprite;

    vec2 uv = corner;
    if (aRotation == 1u) uv = vec2(corner.y, 1.0 - corner.x);
    if (aRotation == 2u) uv = 1.0 - corner;
    if (aRotation == 3u) uv = vec2(1.0 - corner.y, corner.x);
    vTexCoords = uv;
}
