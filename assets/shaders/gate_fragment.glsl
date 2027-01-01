#version 430 core

// Draws the gates and the meter with exact shapes, so they stay sharp at every zoom.
// The numbers of the shapes come from renderer/sprites.cpp. The sizes have to fit to circuit/pins.cpp (4 x 4, inputs at x = 0,
// the output at (4, 2)) and to renderer/component_painter.cpp, which draws the lines to the pins.

in vec2 vLocal;
flat in uint vShape;
out vec4 FragColor; // Multiplied with alpha

const uint AND = 0u;
const uint OR = 1u;
const uint XOR = 2u;
const uint NAND = 3u;
const uint NOR = 4u;
const uint XNOR = 5u;
const uint NOT = 6u;
const uint BUFFER = 7u;
const uint METER = 8u;

const vec3 DARK = vec3(48.0, 44.0, 46.0) / 255.0; // Same as DARK in component_painter.cpp
const vec3 BODY_COLOR = vec3(125.0, 112.0, 113.0) / 255.0;
const vec3 BUBBLE_COLOR = BODY_COLOR; // Not white like a pin, so it looks like a part of the gate
const vec3 METER_COLOR = vec3(244.0, 126.0, 27.0) / 255.0;
const vec3 SCREEN_COLOR = vec3(223.0, 246.0, 245.0) / 255.0;
const vec3 AXIS_COLOR = vec3(90.0, 83.0, 83.0) / 255.0;
const vec3 WAVE_COLOR = vec3(57.0, 123.0, 68.0) / 255.0;

// In grid units. The same numbers are in component_painter.cpp.
const float BORDER = 0.18;
const float BACK = 0.5;   // Of AND, NAND, NOT and BUFFER
const float FRONT = 3.36; // The tip, or where the bubble starts
const float TOP = 0.5;
const float BOTTOM = 3.5;
const float MIDDLE = 2.0;
const float HALF_HEIGHT = 1.5;
const float BUBBLE_RADIUS = 0.36;
const float BUBBLE_BORDER = 0.15;
const float OR_FLAT_END = 1.0;    // The top and bottom of an OR are straight until here
const float OR_BACK_EDGE = 0.3;   // The curved back of an OR: its corners...
const float OR_BACK_DEPTH = 0.95; // ...and its middle
const float XOR_GAP = 0.32;       // Between the extra curve of a XOR and its body

// The back of an OR is a part of this circle
const float OR_BACK_RADIUS = ((OR_BACK_DEPTH - OR_BACK_EDGE) * (OR_BACK_DEPTH - OR_BACK_EDGE) + HALF_HEIGHT * HALF_HEIGHT) / (2.0 * (OR_BACK_DEPTH - OR_BACK_EDGE));
const float OR_BACK_X = OR_BACK_DEPTH - OR_BACK_RADIUS;
// The top and the bottom of an OR are parts of these circles. They meet at the tip.
const float OR_SIDE_RADIUS = ((FRONT - OR_FLAT_END) * (FRONT - OR_FLAT_END) + HALF_HEIGHT * HALF_HEIGHT) / (2.0 * HALF_HEIGHT);

// All distances are negative inside of the shape
float Circle(vec2 p, vec2 middle, float radius) {
    return length(p - middle) - radius;
}

float Rounded_box(vec2 p, vec2 min_corner, vec2 max_corner, float radius) {
    vec2 half_size = (max_corner - min_corner) * 0.5;
    vec2 d = abs(p - (min_corner + max_corner) * 0.5) - half_size + radius;
    return length(max(d, 0.0)) + min(max(d.x, d.y), 0.0) - radius;
}

float Segment(vec2 p, vec2 start, vec2 end) {
    vec2 along = end - start;
    float t = clamp(dot(p - start, along) / dot(along, along), 0.0, 1.0);
    return length(p - start - along * t);
}

float And_body(vec2 p) { // A half circle in front of a rectangle
    float circle_x = FRONT - HALF_HEIGHT;
    return max(length(vec2(max(p.x - circle_x, 0.0), p.y - MIDDLE)) - HALF_HEIGHT, BACK - p.x);
}

float Or_body(vec2 p, float back_shift) {
    float sides = max(Circle(p, vec2(OR_FLAT_END, TOP + OR_SIDE_RADIUS), OR_SIDE_RADIUS), Circle(p, vec2(OR_FLAT_END, BOTTOM - OR_SIDE_RADIUS), OR_SIDE_RADIUS));
    float straight = Rounded_box(p, vec2(-1.0, TOP), vec2(OR_FLAT_END, BOTTOM), 0.0);
    return max(min(sides, straight), -Circle(p, vec2(OR_BACK_X + back_shift, MIDDLE), OR_BACK_RADIUS));
}

float Triangle(vec2 p) {
    vec2 side = vec2(FRONT - BACK, MIDDLE - TOP);
    vec2 outside = normalize(vec2(side.y, -side.x)); // Away from the top side
    vec2 q = vec2(p.x, min(p.y, 2.0 * MIDDLE - p.y)); // The bottom side is the same as the top one
    return max(BACK - p.x, dot(q - vec2(BACK, TOP), outside));
}

float pixel = 0.01; // Grid units per pixel, for smooth edges
vec4 color = vec4(0.0);

// Paints a shape with a border on its inside over everything before
void Paint(float distance, vec3 fill, vec3 border_color, float border) {
    float cover = clamp(0.5 - distance / pixel, 0.0, 1.0);
    float on_border = clamp(0.5 + (distance + border) / pixel, 0.0, 1.0);
    color = vec4(mix(fill, border_color, on_border) * cover, cover) + color * (1.0 - cover);
}

void Paint_line(float distance, vec3 line_color, float width) {
    Paint(distance - width * 0.5, line_color, line_color, 0.0);
}

void Paint_meter(vec2 p) {
    Paint(Rounded_box(p, vec2(BACK), vec2(4.0 - BACK), 0.35), METER_COLOR, DARK, BORDER);
    Paint(Rounded_box(p, vec2(1.0), vec2(3.0), 0.15), SCREEN_COLOR, AXIS_COLOR, 0.08);
    Paint_line(min(Segment(p, vec2(1.3, 1.25), vec2(1.3, 2.7)), Segment(p, vec2(1.3, 2.7), vec2(2.75, 2.7))), AXIS_COLOR, 0.08);
    float wave = Segment(p, vec2(1.45, 2.35), vec2(1.75, 2.35)); // A short pulse
    wave = min(wave, Segment(p, vec2(1.75, 2.35), vec2(1.75, 1.5)));
    wave = min(wave, Segment(p, vec2(1.75, 1.5), vec2(2.3, 1.5)));
    wave = min(wave, Segment(p, vec2(2.3, 1.5), vec2(2.3, 2.35)));
    wave = min(wave, Segment(p, vec2(2.3, 2.35), vec2(2.7, 2.35)));
    Paint_line(wave, WAVE_COLOR, 0.12);
}

void main() {
    vec2 p = vLocal;
    vec2 change = fwidth(p);
    pixel = max(max(change.x, change.y), 1e-5);

    if (vShape == METER) {
        Paint_meter(p);
    } else {
        float body;
        if (vShape == AND || vShape == NAND) {
            body = And_body(p);
        } else if (vShape == OR || vShape == NOR) {
            body = Or_body(p, 0.0);
        } else if (vShape == XOR || vShape == XNOR) {
            body = Or_body(p, XOR_GAP);
        } else {
            body = Triangle(p);
        }
        Paint(body, BODY_COLOR, DARK, BORDER);

        if (vShape == XOR || vShape == XNOR) { // The extra curve, where the normal back of an OR is
            float curve = abs(Circle(p, vec2(OR_BACK_X, MIDDLE), OR_BACK_RADIUS));
            Paint_line(max(curve, abs(p.y - MIDDLE) - (HALF_HEIGHT - BORDER * 0.5)), DARK, BORDER);
        }
        if (vShape == NAND || vShape == NOR || vShape == XNOR || vShape == NOT) {
            Paint(Circle(p, vec2(4.0 - BUBBLE_RADIUS, MIDDLE), BUBBLE_RADIUS), BUBBLE_COLOR, DARK, BUBBLE_BORDER);
        }
    }
    FragColor = color;
}
