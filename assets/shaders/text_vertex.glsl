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
layout(location = 2) in vec2 aUvMin;
layout(location = 3) in vec2 aUvMax;
layout(location = 4) in vec4 aColor;
layout(location = 5) in uint aRotation; // 0 = normal, 1 = from top to bottom, 3 = from bottom to top

out vec2 vTexCoords;
out vec4 vColor;

void main() {
    vec2 corner = Get_corner();
    gl_Position = Grid_to_screen(aPos + corner * aSize);
    vec2 letter_corner = corner; // Which corner of the letter is here?
    if (aRotation == 1u) {
        letter_corner = vec2(corner.y, 1.0 - corner.x);
    } else if (aRotation == 3u) {
        letter_corner = vec2(1.0 - corner.y, corner.x);
    }
    vTexCoords = mix(aUvMin, aUvMax, letter_corner);
    vColor = aColor;
}
