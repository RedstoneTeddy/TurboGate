#version 430 core

in vec2 vLocalPx;
flat in vec2 vHalfSizePx;
in vec4 vColor;
out vec4 FragColor;

void main() {
    vec2 coverage = clamp(vHalfSizePx - abs(vLocalPx) + 0.5, 0.0, 1.0);
    FragColor = vec4(vColor.rgb, vColor.a * coverage.x * coverage.y);
}
