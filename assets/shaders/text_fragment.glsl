#version 430 core

// The font texture does not contain the letters themselves, but the distance to their edge (0.5 = edge).
// So letters are sharp at every zoom level.
uniform sampler2D uFont;

in vec2 vTexCoords;
in vec4 vColor;
out vec4 FragColor;

void main() {
    float distance = texture(uFont, vTexCoords).r - 0.5;
    float pixel_size = max(fwidth(distance), 0.0001);
    float coverage = clamp(distance / pixel_size + 0.5, 0.0, 1.0);
    FragColor = vec4(vColor.rgb, vColor.a * coverage);
}
