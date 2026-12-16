#version 430 core

uniform float uZoom;

in vec2 vGridPos;
out vec4 FragColor;

// How much of this pixel is covered by grid lines with this distance (in grid units)?
float Get_line(float spacing) {
    vec2 distance_px = abs(fract(vGridPos / spacing + 0.5) - 0.5) * spacing * uZoom;
    float coverage = clamp(1.0 - min(distance_px.x, distance_px.y), 0.0, 1.0);
    // Slowly fade out when the lines get too close to each other
    return coverage * smoothstep(5.0, 14.0, spacing * uZoom);
}

void main() {
    float strength = max(0.07 * Get_line(1.0), 0.16 * Get_line(8.0));
    FragColor = vec4(0.1, 0.15, 0.3, strength);
}
