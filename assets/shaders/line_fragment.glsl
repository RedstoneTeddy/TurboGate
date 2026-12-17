#version 430 core

in vec2 vLocalPx;
flat in vec2 vHalfSizePx;
in vec4 vColor;
flat in vec4 vStripeColor;
in vec2 vGridPos;
out vec4 FragColor;

const float STRIPE_LENGTH = 0.8; // In grid units

// 0 = normal color, 1 = stripe color. The stripes are diagonal and depend only on the position on the canvas,
// so they continue at corners, and fit together where two wires lie on top of each other.
float Get_stripe() {
    float position = (vGridPos.x + vGridPos.y) / (2.0 * STRIPE_LENGTH);
    float distance_to_edge = abs(fract(position) - 0.5) * 2.0;
    float smoothness = clamp(fwidth(position), 0.001, 0.5); // If the stripes are too small to see, the colors get mixed
    return smoothstep(0.5 - smoothness, 0.5 + smoothness, distance_to_edge);
}

void main() {
    vec2 coverage = clamp(vHalfSizePx - abs(vLocalPx) + 0.5, 0.0, 1.0);
    vec3 color = mix(vColor.rgb, vStripeColor.rgb, vStripeColor.a * Get_stripe());
    FragColor = vec4(color, vColor.a * coverage.x * coverage.y);
}
